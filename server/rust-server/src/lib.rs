pub mod client_msg;
pub mod config;
pub mod data;
pub mod features;
pub mod http;
pub mod lua_bundles;
pub mod models;
pub mod module_builder;
pub mod response;
pub mod storage;
pub mod tls;
pub mod utils;
pub mod ws;

use anyhow::Context;
use axum::serve::ListenerExt;
use indexmap::IndexMap;
use std::collections::HashMap;
use std::net::SocketAddr;
use std::path::{Path, PathBuf};
use std::sync::Arc;
use tokio::net::TcpListener;
use tokio::sync::{RwLock, mpsc, watch};
use uuid::Uuid;

use notify::{Event, EventKind, RecursiveMode, Watcher};

use crate::models::BaseModuleData;
use crate::storage::Storage;

#[derive(Clone)]
pub struct AppState {
    pub storage: Storage,
    pub base_module: BaseModuleData,
    pub raw_module: Option<Vec<u8>>,
    pub live_replies: Arc<RwLock<HashMap<String, HashMap<Uuid, mpsc::UnboundedSender<Vec<u8>>>>>>,
    pub shutdown_tx: watch::Sender<bool>,
    pub language_translations: Arc<RwLock<IndexMap<String, serde_json::Value>>>,
    pub has_connections: Arc<std::sync::atomic::AtomicBool>,
    pub last_internal_write_ms: Arc<std::sync::atomic::AtomicU64>,
}

impl AppState {
    pub fn mark_internal_write(&self) {
        let now_ms = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap_or_default()
            .as_millis() as u64;
        self.last_internal_write_ms
            .store(now_ms, std::sync::atomic::Ordering::Relaxed);
    }

    pub fn is_recent_internal_write(&self, window_ms: u64) -> bool {
        let last = self
            .last_internal_write_ms
            .load(std::sync::atomic::Ordering::Relaxed);
        if last == 0 {
            return false;
        }
        let now_ms = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap_or_default()
            .as_millis() as u64;
        now_ms.saturating_sub(last) < window_ms
    }
}

/// Standalone TCP server entry point.
pub async fn run() {
    // A provider may already have been installed by another Rust component in
    // the process. In that case the existing provider is still usable.
    let _ = rustls::crypto::ring::default_provider().install_default();

    let (shutdown_tx, _startup_shutdown_rx) = watch::channel(false);
    let _ = SHUTDOWN_TX.set(shutdown_tx.clone());
    let state = match initialize_app_state(shutdown_tx).await {
        Ok(state) => state,
        Err(error) => {
            tracing::error!("server initialization failed: {error:#}");
            return;
        }
    };

    if SERVER_STOP_REQUESTED.load(AtomicOrdering::Acquire) {
        let _ = state.shutdown_tx.send(true);
    }
    let shutdown_watch = state.shutdown_tx.subscribe();
    tokio::spawn(watch_content_dirs(state.clone(), shutdown_watch));

    if let Err(error) = boot_servers(state, None, false).await {
        tracing::error!("server startup failed: {error:#}");
    }
}

async fn initialize_app_state(shutdown_tx: watch::Sender<bool>) -> anyhow::Result<AppState> {
    let base_module = parse_embedded_base_module().context("failed to parse embedded base module")?;
    let cloud_path = cloud_dir_path().context("failed to resolve the cloud directory path")?;
    let storage = Storage::load_or_init(cloud_path, data::DEFAULT_AVATAR_PNG)
        .await
        .context("failed to initialize storage")?;

    features::init(storage.root_dir());
    lua_bundles::install_bundled_scripts(storage.root_dir()).await;

    let added = storage
        .scan_new_content()
        .await
        .context("failed to scan for new content")?;
    if !added.is_empty() {
        tracing::info!("found {} new file(s)", added.len());
    }

    handle_boot_config_arg(&storage)
        .await
        .context("failed to apply boot config override")?;
    let raw_module = load_raw_module_arg().context("failed to load raw module override")?;

    // Populate translations: English from the seed module, plus user languages
    // stored on disk. Invalid user files are logged and skipped.
    let mut language_translations: IndexMap<String, serde_json::Value> = IndexMap::new();
    let seed_languages: Vec<nl_parser::module::Language> =
        serde_json::from_value(base_module.languages_json.clone()).unwrap_or_default();

    if let Some(en) = seed_languages.iter().find(|language| language.code == "en") {
        if let Some(ref translations) = en.translations {
            language_translations.insert("en".to_string(), translations.clone());
        }
    }

    for entry in storage.log_entries().await {
        if entry.entry_type != "Language" || entry.deleted_at.is_some() {
            continue;
        }
        let content = match storage.read_entry_content(entry.entry_id).await {
            Ok(Some(content)) => content,
            Ok(None) => continue,
            Err(error) => {
                tracing::warn!("failed to read language '{}': {error}", entry.name);
                continue;
            }
        };
        match serde_json::from_str::<serde_json::Value>(&content) {
            Ok(value) => {
                if let Ok(canonical) = nl_parser::module::translations_json_string(&value) {
                    if canonical != content {
                        if let Err(error) = storage
                            .write_entry_content(entry.entry_id, &canonical)
                            .await
                        {
                            tracing::warn!("failed to normalize language '{}': {error}", entry.name);
                        } else {
                            tracing::info!("normalized language file '{}'", entry.name);
                        }
                    }
                }
                language_translations.entry(entry.name).or_insert(value);
            }
            Err(error) => tracing::warn!("invalid language JSON '{}': {error}", entry.name),
        }
    }

    Ok(AppState {
        storage,
        base_module,
        raw_module,
        live_replies: Arc::new(RwLock::new(HashMap::new())),
        shutdown_tx,
        language_translations: Arc::new(RwLock::new(language_translations)),
        has_connections: Arc::new(std::sync::atomic::AtomicBool::new(false)),
        last_internal_write_ms: Arc::new(std::sync::atomic::AtomicU64::new(0)),
    })
}

async fn boot_servers(
    state: AppState,
    startup: Option<std::sync::mpsc::SyncSender<Result<(), String>>>,
    embedded: bool,
) -> anyhow::Result<()> {
    let mut startup = startup;
    let result = boot_servers_inner(state, &mut startup, embedded).await;
    if let Err(error) = &result {
        if let Some(sender) = startup.take() {
            let message = format!("{error:#}");
            set_server_error(message.clone());
            let _ = sender.send(Err(message));
        }
    }
    result
}

async fn boot_servers_inner(
    state: AppState,
    startup: &mut Option<std::sync::mpsc::SyncSender<Result<(), String>>>,
    embedded: bool,
) -> anyhow::Result<()> {
    let http_addr = SocketAddr::from(([127, 0, 0, 1], config::HTTP_PORT));
    let ws_addr = SocketAddr::from(([127, 0, 0, 1], config::WS_PORT));

    let ws_tls = std::env::var("WS_TLS").unwrap_or_else(|_| "true".to_string());
    let ws_tls_enabled = ws_tls != "false";
    let (cert_path, key_path) = tls_paths();

    let http_listener = TcpListener::bind(http_addr)
        .await
        .context("failed to bind HTTP port 30031")?;
    tracing::info!("http on {http_addr}");
    let http_server = axum::serve(
        http_listener,
        http::router(state.clone()).into_make_service_with_connect_info::<SocketAddr>(),
    );

    let mut shutdown_rx = state.shutdown_tx.subscribe();

    // Standalone mode retains the short idle exit. The DLL-hosted backend must
    // stay alive while the game finishes loading, before its first HTTP/WS call.
    // NL_IDLE_TIMEOUT_SECS=0 disables the timer explicitly in either mode.
    let default_idle_secs = if embedded { 0 } else { 40 };
    let idle_secs: u64 = std::env::var("NL_IDLE_TIMEOUT_SECS")
        .ok()
        .and_then(|value| value.parse().ok())
        .unwrap_or(default_idle_secs);
    let has_conn = state.has_connections.clone();
    let idle_timeout = async move {
        if idle_secs == 0 {
            std::future::pending::<()>().await;
        } else {
            tokio::time::sleep(std::time::Duration::from_secs(idle_secs)).await;
            if !has_conn.load(std::sync::atomic::Ordering::Relaxed) {
                tracing::info!("no connections received within {idle_secs} seconds, shutting down");
            } else {
                std::future::pending::<()>().await;
            }
        }
    };

    if ws_tls_enabled {
        tls::ensure_self_signed_certs(&cert_path, &key_path)
            .context("failed to ensure TLS certificates")?;
        let rustls_config = tls::load_rustls_config(&cert_path, &key_path)
            .await
            .context("failed to load TLS config")?;

        // Bind both sockets before reporting readiness. This catches occupied
        // ports deterministically instead of mistaking another local process for
        // our server. axum-server owns the already-bound TLS listener from here.
        let ws_listener = std::net::TcpListener::bind(ws_addr)
            .context("failed to bind WebSocket port 30030")?;
        ws_listener
            .set_nonblocking(true)
            .context("failed to configure WebSocket listener")?;
        let ws_server = axum_server::from_tcp_rustls(ws_listener, rustls_config)
            .serve(ws::router(state.clone()).into_make_service_with_connect_info::<SocketAddr>());
        tracing::info!("wss on {ws_addr}");
        notify_startup_ready(startup);

        tokio::select! {
            result = http_server => {
                if let Err(error) = result { tracing::error!("HTTP server error: {error}"); }
            }
            result = ws_server => {
                if let Err(error) = result { tracing::error!("WSS server error: {error}"); }
            }
            _ = wait_for_embedded_shutdown(&mut shutdown_rx) => {}
            _ = idle_timeout => {}
            _ = wait_for_ctrl_c(!embedded) => {
                if !embedded { tracing::info!("shutting down"); }
            }
        }
    } else {
        let ws_listener = TcpListener::bind(ws_addr)
            .await
            .context("failed to bind WebSocket port 30030")?;
        tracing::info!("ws on {ws_addr}");
        let ws_server = axum::serve(
            ws_listener,
            ws::router(state.clone()).into_make_service_with_connect_info::<SocketAddr>(),
        );
        notify_startup_ready(startup);

        tokio::select! {
            result = http_server => {
                if let Err(error) = result { tracing::error!("HTTP server error: {error}"); }
            }
            result = ws_server => {
                if let Err(error) = result { tracing::error!("WS server error: {error}"); }
            }
            _ = wait_for_embedded_shutdown(&mut shutdown_rx) => {}
            _ = idle_timeout => {}
            _ = wait_for_ctrl_c(!embedded) => {
                if !embedded { tracing::info!("shutting down"); }
            }
        }
    }

    Ok(())
}

fn notify_startup_ready(
    startup: &mut Option<std::sync::mpsc::SyncSender<Result<(), String>>>,
) {
    if let Some(sender) = startup.take() {
        let _ = sender.send(Ok(()));
    }
}

async fn wait_for_ctrl_c(enabled: bool) {
    if enabled {
        if let Err(error) = tokio::signal::ctrl_c().await {
            tracing::warn!("failed to listen for Ctrl-C: {error}");
        }
    } else {
        std::future::pending::<()>().await;
    }
}

fn cloud_dir_path() -> anyhow::Result<PathBuf> {
    let path = if let Some(path) = CLOUD_PATH_OVERRIDE.get() {
        path.clone()
    } else if let Ok(path) = std::env::var("NL_CLOUD_PATH") {
        PathBuf::from(path)
    } else {
        let exe = std::env::current_exe().context("failed to get current exe path")?;
        let dir = exe.parent().unwrap_or_else(|| Path::new("."));
        dir.join("nl")
    };

    if let Some(parent) = path.parent().filter(|parent| !parent.as_os_str().is_empty()) {
        std::fs::create_dir_all(parent)
            .with_context(|| format!("failed to create {}", parent.display()))?;
    }
    Ok(path)
}

fn tls_paths() -> (String, String) {
    let install_dir = CLOUD_PATH_OVERRIDE
        .get()
        .and_then(|cloud_dir| cloud_dir.parent().map(Path::to_path_buf));

    let resolve = |environment_key: &str, default_path: &str| {
        if let Ok(path) = std::env::var(environment_key) {
            return path;
        }
        install_dir
            .as_ref()
            .map(|dir| dir.join(default_path).to_string_lossy().into_owned())
            .unwrap_or_else(|| default_path.to_string())
    };

    (
        resolve("TLS_CERT", config::TLS_CERT_PATH),
        resolve("TLS_KEY", config::TLS_KEY_PATH),
    )
}

async fn wait_for_embedded_shutdown(rx: &mut watch::Receiver<bool>) {
    loop {
        if *rx.borrow() {
            break;
        }
        if rx.changed().await.is_err() {
            break;
        }
    }
}

fn arg_value(args: &[String], flag: &str) -> anyhow::Result<Option<String>> {
    let Some(index) = args.iter().position(|arg| arg == flag) else {
        return Ok(None);
    };

    args.get(index + 1)
        .cloned()
        .map(Some)
        .ok_or_else(|| anyhow::anyhow!("{flag} requires a path"))
}

fn read_file(path: impl AsRef<Path>, label: &str) -> anyhow::Result<Vec<u8>> {
    let path = path.as_ref();
    std::fs::read(path).with_context(|| format!("failed to read {label} {}", path.display()))
}

fn load_raw_module_arg() -> anyhow::Result<Option<Vec<u8>>> {
    let args: Vec<String> = std::env::args().collect();

    if let Some(path) = arg_value(&args, "--raw-module")? {
        let data = read_file(&path, "raw module")?;
        return Ok(Some(data));
    }

    if let Some(path) = arg_value(&args, "--raw-decrypted-module")? {
        let data = read_file(&path, "decrypted module")?;
        let encrypted =
            nl_parser::pipeline::save_module(&data).context("failed to compress+encrypt module")?;
        tracing::info!("encrypted module: {} bytes", encrypted.len());
        return Ok(Some(encrypted));
    }

    if let Some(path) = arg_value(&args, "--reencrypt-module")? {
        let data = read_file(&path, "module")?;
        let decompressed = nl_parser::pipeline::load_module(&data)
            .context("failed to decrypt+decompress module")?;
        let encrypted = nl_parser::pipeline::save_module(&decompressed)
            .context("failed to compress+encrypt module")?;
        tracing::info!("reencrypted module: {} bytes", encrypted.len());
        return Ok(Some(encrypted));
    }

    Ok(None)
}

async fn handle_boot_config_arg(storage: &Storage) -> anyhow::Result<()> {
    let args: Vec<String> = std::env::args().collect();
    let Some(entry_id_str) = arg_value(&args, "--boot-config")? else {
        return Ok(());
    };
    match entry_id_str.parse::<i32>() {
        Ok(entry_id) => {
            let log = storage.log_entries().await;
            if log
                .iter()
                .any(|entry| entry.entry_id == entry_id && entry.entry_type == "Config")
            {
                storage
                    .set_last_loaded_config(Some(entry_id))
                    .await
                    .context("failed to set boot config")?;
                tracing::info!("boot config: #{entry_id}");
            } else {
                tracing::warn!(
                    "--boot-config {} specified but no matching config entry found",
                    entry_id_str
                );
            }
        }
        Err(error) => {
            tracing::warn!(
                "--boot-config requires a numeric entry_id, got '{}'",
                entry_id_str
            );
            let _ = error;
        }
    }
    Ok(())
}

async fn watch_content_dirs(state: AppState, mut shutdown_rx: watch::Receiver<bool>) {
    let (tx, mut rx) = mpsc::channel::<PathBuf>(64);
    let mut watcher = match notify::recommended_watcher(move |e: Result<Event, notify::Error>| {
        if let Ok(e) = e {
            if !matches!(e.kind, EventKind::Access(_)) {
                for path in e.paths {
                    if path
                        .file_name()
                        .and_then(|n| n.to_str())
                        .is_some_and(|n| n.starts_with('.') && n.ends_with(".tmp"))
                    {
                        continue;
                    }
                    let _ = tx.try_send(path);
                }
            }
        }
    }) {
        Ok(w) => w,
        Err(e) => {
            tracing::error!("watch: failed to create watcher: {e}");
            return;
        }
    };

    let root = state.storage.root_dir().to_path_buf();
    for sub in ["configs", "scripts", "styles", "languages", ".trash"] {
        let dir = root.join(sub);
        if dir.exists() {
            let _ = watcher.watch(&dir, RecursiveMode::NonRecursive);
        }
    }

    tracing::info!("watching {}", root.display());

    let mut debounce = tokio::time::interval(std::time::Duration::from_millis(500));
    let mut pending = false;
    let mut changed_paths: std::collections::HashSet<PathBuf> = std::collections::HashSet::new();

    loop {
        tokio::select! {
            path = rx.recv() => {
                match path {
                    Some(p) => {
                        changed_paths.insert(p);
                        pending = true;
                        debounce.reset();
                    }
                    None => {
                        tracing::warn!("watch: filesystem watcher channel closed");
                        break;
                    }
                }
            }
            _ = debounce.tick(), if pending => {
                pending = false;
                let paths = std::mem::take(&mut changed_paths);

                if state.is_recent_internal_write(800) {
                    continue;
                }

                let username = state.storage.username().await;

                let new_entries = match state.storage.scan_new_content().await {
                    Ok(e) => e,
                    Err(e) => { tracing::error!("watch: scan: {e}"); Vec::new() }
                };
                for entry in &new_entries {
                    let content = state.storage.read_entry_content(entry.entry_id).await.ok().flatten();
                    if entry.entry_type == "Language" {
                        if let Some(ref c) = content {
                            if let Ok(value) = serde_json::from_str::<serde_json::Value>(c) {
                                state.language_translations.write().await.insert(entry.name.clone(), value);
                            }
                        }
                    }
                    send_live_insert(&state, entry, &username, content.as_deref()).await;
                }

                let new_trash = match state.storage.scan_new_trash().await {
                    Ok(e) => e,
                    Err(e) => { tracing::error!("watch: trash scan: {e}"); Vec::new() }
                };
                for entry in &new_trash {
                    send_live_insert(&state, entry, &username, None).await;
                }

                for path in &paths {
                    if let Some((entry_id, entry_type, name, _ext)) = parse_watched_file(path) {
                        let log = state.storage.log_entries().await;
                        if let Some(entry) = log.iter().find(|e| {
                            e.entry_id == entry_id
                                && Storage::matches_sanitized_name(&e.name, &name)
                        }) {
                            if entry.deleted_at.is_none() {
                                if let Ok(Some(content)) = state.storage.read_entry_content(entry_id).await {
                                    if entry.entry_type == "Language" {
                                        if let Ok(value) = serde_json::from_str::<serde_json::Value>(&content) {
                                            state.language_translations.write().await.insert(entry.name.clone(), value);
                                        }
                                        continue;
                                    }
                                    if let Ok(reply) = crate::response::build_live_update_reply(
                                        entry_id as u32, entry_type, &content,
                                    ) {
                                        let live = state.live_replies.read().await;
                                        for conns in live.values() {
                                            for sender in conns.values() {
                                                let _ = sender.send(reply.clone());
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                match state.storage.sync_removed().await {
                    Ok(removed) => {
                        for entry in &removed {
                            let entry_type_id = crate::response::entry_type_id_from_name(&entry.entry_type);
                            if let Ok(reply) = crate::response::build_live_delete_reply(
                                entry.entry_id as u32, entry_type_id,
                            ) {
                                let live = state.live_replies.read().await;
                                for conns in live.values() {
                                    for sender in conns.values() {
                                        let _ = sender.send(reply.clone());
                                    }
                                }
                            }
                        }
                    }
                    Err(e) => tracing::error!("watch: sync_removed: {e}"),
                }
            }
            _ = shutdown_rx.changed() => {
                if *shutdown_rx.borrow() { break; }
            }
        }
    }
}

async fn send_live_insert(
    state: &AppState,
    entry: &storage::LogEntryData,
    author: &str,
    content: Option<&str>,
) {
    let reply = match crate::response::build_live_insert_reply(
        entry.entry_id as u32,
        entry.timestamp as u32,
        &entry.entry_type,
        &entry.name,
        author,
        content,
    ) {
        Ok(r) => r,
        Err(e) => {
            tracing::error!("watch: build reply: {e}");
            return;
        }
    };
    let live = state.live_replies.read().await;
    for conns in live.values() {
        for sender in conns.values() {
            let _ = sender.send(reply.clone());
        }
    }
}

/// Parse a watched file path into (entry_id, entry_type_id, name, extension).
fn parse_watched_file(path: &Path) -> Option<(i32, u32, String, String)> {
    let ext = path.extension()?.to_str()?;
    let fname = path.file_name()?.to_str()?;
    let stem = fname.strip_suffix(&format!(".{}", ext))?;
    let pos = stem.find('_')?;
    let id: i32 = stem[..pos].parse().ok()?;
    let name = stem[pos + 1..].to_string();
    let entry_type = match ext {
        "cfg" => 0u32,
        "lua" => 1,
        "style" => 2,
        "lang" => 3,
        _ => return None,
    };
    Some((id, entry_type, name, ext.to_string()))
}

fn parse_embedded_base_module() -> anyhow::Result<BaseModuleData> {
    use nl_parser::{module::Module, pipeline};

    let flat = pipeline::load_module(data::SEED_MODULE_BIN)
        .context("failed to decrypt+decompress seed module")?;
    let base = Module::base_from_flatbuffer(&flat)
        .context("failed to parse base module from flatbuffer")?;
    let skin_data_msgpack =
        Module::extract_raw_skin_data(&flat).context("failed to extract skin data")?;
    let languages_json =
        serde_json::to_value(&base.languages).context("failed to serialize languages")?;

    Ok(BaseModuleData {
        name: "default".to_string(),
        version: base.version as i32,
        author: base.author,
        checksum: base.checksum as i32,
        buffer_capacity: base.buffer_capacity as i32,
        enabled: base.enabled as i32,
        skin_data_msgpack,
        languages_json,
    })
}

// ---------------------------------------------------------------------------
// Optional in-memory transport for integrations using the pipe FFI. The C++
// DLL currently uses the separate loopback entry point so existing HTTP and
// WebSocket clients keep talking to 127.0.0.1:30030/30031. This legacy path
// still serves the same routers over in-memory streams when explicitly started.
// ---------------------------------------------------------------------------

use std::collections::VecDeque;
use std::ffi::CStr;
use std::os::raw::c_char;
use std::sync::OnceLock;
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering as AtomicOrdering};
use std::sync::{Mutex as StdMutex, Mutex};

use tokio::io::{AsyncRead, AsyncWrite, ReadBuf};
use tokio::sync::mpsc as tokio_mpsc;

static SHUTDOWN_TX: OnceLock<watch::Sender<bool>> = OnceLock::new();
static WS_LISTENER_TX: OnceLock<tokio_mpsc::UnboundedSender<PipeEnd>> = OnceLock::new();
static CLOUD_PATH_OVERRIDE: OnceLock<PathBuf> = OnceLock::new();
static LAST_SERVER_ERROR: OnceLock<Mutex<String>> = OnceLock::new();
static SERVER_START_ATTEMPTED: AtomicBool = AtomicBool::new(false);
static SERVER_STOP_REQUESTED: AtomicBool = AtomicBool::new(false);
static SERVER_EXITED: AtomicBool = AtomicBool::new(true);
static SERVER_THREAD: OnceLock<Mutex<Option<std::thread::JoinHandle<()>>>> = OnceLock::new();

fn set_server_error(message: String) {
    let mut slot = LAST_SERVER_ERROR
        .get_or_init(|| Mutex::new(String::new()))
        .lock()
        .unwrap_or_else(|poisoned| poisoned.into_inner());
    *slot = message;
}

// --------------------------------------------------------------------------
// Pipe plumbing
// --------------------------------------------------------------------------

/// One in-memory connection. `in_rx` carries client→server bytes (consumed by
/// the async stream), `out_q` carries server→client bytes (drained by the
/// loader's recv shim on the game side).
struct PipeEnd {
    in_rx: tokio_mpsc::UnboundedReceiver<Vec<u8>>,
    in_tx_clone: tokio_mpsc::UnboundedSender<Vec<u8>>,
    out_q: Arc<StdMutex<VecDeque<u8>>>,
    closed: Arc<std::sync::atomic::AtomicBool>,
}

struct PipeGameSide {
    in_tx: tokio_mpsc::UnboundedSender<Vec<u8>>,
    out_q: Arc<StdMutex<VecDeque<u8>>>,
    closed: Arc<std::sync::atomic::AtomicBool>,
}

static PIPES: OnceLock<StdMutex<HashMap<u32, PipeGameSide>>> = OnceLock::new();
static NEXT_PIPE: AtomicU32 = AtomicU32::new(1);

fn pipes() -> &'static StdMutex<HashMap<u32, PipeGameSide>> {
    PIPES.get_or_init(|| StdMutex::new(HashMap::new()))
}

fn make_pipe() -> (u32, PipeEnd) {
    let (in_tx, in_rx) = tokio_mpsc::unbounded_channel::<Vec<u8>>();
    let out_q = Arc::new(StdMutex::new(VecDeque::new()));
    let closed = Arc::new(std::sync::atomic::AtomicBool::new(false));
    let id = NEXT_PIPE.fetch_add(1, AtomicOrdering::Relaxed);
    let game = PipeGameSide {
        in_tx: in_tx.clone(),
        out_q: out_q.clone(),
        closed: closed.clone(),
    };
    pipes().lock().unwrap().insert(id, game);
    let end = PipeEnd {
        in_rx,
        in_tx_clone: in_tx,
        out_q,
        closed,
    };
    (id, end)
}

/// AsyncRead/AsyncWrite adapter over the in-memory pipe — this is what hyper
/// treats as the "socket".
struct PipeStream {
    in_rx: tokio_mpsc::UnboundedReceiver<Vec<u8>>,
    cur: std::io::Cursor<Vec<u8>>,
    out_q: Arc<StdMutex<VecDeque<u8>>>,
    closed: Arc<std::sync::atomic::AtomicBool>,
}

impl PipeStream {
    fn from_end(end: PipeEnd) -> Self {
        PipeStream {
            in_rx: end.in_rx,
            cur: std::io::Cursor::new(Vec::new()),
            out_q: end.out_q,
            closed: end.closed,
        }
    }
}

impl AsyncRead for PipeStream {
    fn poll_read(
        mut self: std::pin::Pin<&mut Self>,
        cx: &mut std::task::Context<'_>,
        buf: &mut ReadBuf<'_>,
    ) -> std::task::Poll<std::io::Result<()>> {
        loop {
            if self.cur.position() < self.cur.get_ref().len() as u64 {
                let n = std::io::Read::read(&mut self.cur, buf.initialize_unfilled())?;
                buf.advance(n);
                return std::task::Poll::Ready(Ok(()));
            }
            match self.in_rx.poll_recv(cx) {
                std::task::Poll::Ready(Some(bytes)) => {
                    self.cur = std::io::Cursor::new(bytes);
                }
                std::task::Poll::Ready(None) => {
                    return std::task::Poll::Ready(Ok(())); // EOF
                }
                std::task::Poll::Pending => return std::task::Poll::Pending,
            }
        }
    }
}

impl AsyncWrite for PipeStream {
    fn poll_write(
        self: std::pin::Pin<&mut Self>,
        _cx: &mut std::task::Context<'_>,
        buf: &[u8],
    ) -> std::task::Poll<std::io::Result<usize>> {
        self.out_q.lock().unwrap().extend(buf.iter().copied());
        std::task::Poll::Ready(Ok(buf.len()))
    }

    fn poll_flush(
        self: std::pin::Pin<&mut Self>,
        _cx: &mut std::task::Context<'_>,
    ) -> std::task::Poll<std::io::Result<()>> {
        std::task::Poll::Ready(Ok(()))
    }

    fn poll_shutdown(
        self: std::pin::Pin<&mut Self>,
        _cx: &mut std::task::Context<'_>,
    ) -> std::task::Poll<std::io::Result<()>> {
        self.closed.store(true, std::sync::atomic::Ordering::Relaxed);
        std::task::Poll::Ready(Ok(()))
    }
}

// --------------------------------------------------------------------------
// Listener feeding axum::serve with TLS-wrapped pipe streams
// --------------------------------------------------------------------------

struct PipeListener {
    rx: tokio_mpsc::UnboundedReceiver<PipeEnd>,
    acceptor: tokio_rustls::TlsAcceptor,
}

impl axum::serve::Listener for PipeListener {
    type Io = tokio_rustls::server::TlsStream<PipeStream>;
    type Addr = SocketAddr;

    fn local_addr(&self) -> std::io::Result<Self::Addr> {
        // Pipes have no OS endpoint. Use the same synthetic loopback identity
        // supplied for accepted connections.
        Ok(SocketAddr::from(([127, 0, 0, 1], 0)))
    }

    async fn accept(&mut self) -> (Self::Io, Self::Addr) {
        loop {
            if let Some(end) = self.rx.recv().await {
                let stream = PipeStream::from_end(end);
                match self.acceptor.accept(stream).await {
                    Ok(tls) => {
                        return (tls, SocketAddr::from(([127, 0, 0, 1], 0)));
                    }
                    Err(e) => {
                        tracing::warn!("pipe TLS accept failed: {e}");
                    }
                }
            } else {
                // channel closed; park forever
                std::future::pending::<()>().await;
            }
        }
    }
}

fn build_tls_acceptor() -> anyhow::Result<tokio_rustls::TlsAcceptor> {
    use rcgen::generate_simple_self_signed;
    let subject_alt_names = vec!["localhost".to_string(), "127.0.0.1".to_string()];
    let rcgen::CertifiedKey { cert, key_pair } = generate_simple_self_signed(subject_alt_names)?;
    let certs = vec![rustls::pki_types::CertificateDer::from(cert.der().to_vec())];
    let key = rustls::pki_types::PrivateKeyDer::try_from(key_pair.serialize_der())
        .map_err(|e| anyhow::anyhow!("key der: {e}"))?;
    let mut cfg = rustls::ServerConfig::builder()
        .with_no_client_auth()
        .with_single_cert(certs, key)?;
    cfg.alpn_protocols = vec![b"http/1.1".to_vec()];
    Ok(tokio_rustls::TlsAcceptor::from(std::sync::Arc::new(cfg)))
}

/// Serve the websocket router purely over in-memory pipes.
async fn serve_pipes(state: AppState) {
    let acceptor = match build_tls_acceptor() {
        Ok(a) => a,
        Err(e) => {
            tracing::error!("embedded TLS setup failed: {e}");
            return;
        }
    };
    let (tx, rx) = tokio_mpsc::unbounded_channel::<PipeEnd>();
    let _ = WS_LISTENER_TX.set(tx);

    // Axum's TapIo adapter provides Connected<IncomingStream<...>> for a custom
    // listener's address type, preserving the websocket route's SocketAddr
    // ConnectInfo extractor without inventing a TCP connection.
    let listener = PipeListener { rx, acceptor }.tap_io(|_| {});
    let make_svc = ws::router(state.clone()).into_make_service_with_connect_info::<SocketAddr>();

    let mut shutdown_rx = state.shutdown_tx.subscribe();
    tokio::select! {
        r = axum::serve(listener, make_svc).into_future() => {
            if let Err(e) = r { tracing::error!("pipe ws server error: {e}"); }
        }
        _ = wait_for_embedded_shutdown(&mut shutdown_rx) => {}
    }
}

use std::future::IntoFuture;

// --------------------------------------------------------------------------
// FFI — pipe socket API used by the loader's wsock32 shim
// --------------------------------------------------------------------------

/// Create a new in-memory connection to the embedded "server".
/// Returns pipe id (>0) or 0 on failure.
#[unsafe(no_mangle)]
pub extern "C" fn nl_pipe_connect() -> u32 {
    let (id, end) = make_pipe();
    if let Some(tx) = WS_LISTENER_TX.get() {
        if tx.send(end).is_ok() {
            return id;
        }
    }
    // not listening: drop
    pipes().lock().unwrap().remove(&id);
    0
}

/// Game→server bytes (hooked WSASend/send). Returns bytes accepted or -1.
#[unsafe(no_mangle)]
pub extern "C" fn nl_pipe_write(id: u32, buf: *const u8, len: u32) -> i32 {
    if buf.is_null() || len == 0 {
        return 0;
    }
    let bytes = unsafe { std::slice::from_raw_parts(buf, len as usize) }.to_vec();
    let map = pipes().lock().unwrap();
    if let Some(p) = map.get(&id) {
        if p.in_tx.send(bytes).is_ok() {
            return len as i32;
        }
    }
    -1
}

/// Server→game bytes (hooked WSARecv/recv). Non-blocking pull.
/// Returns number of bytes copied, 0 if none available, -1 if pipe dead.
#[unsafe(no_mangle)]
pub extern "C" fn nl_pipe_read(id: u32, buf: *mut u8, len: u32) -> i32 {
    if buf.is_null() || len == 0 {
        return 0;
    }
    let mut map = pipes().lock().unwrap();
    if let Some(p) = map.get_mut(&id) {
        let mut q = p.out_q.lock().unwrap();
        if q.is_empty() {
            if p.closed.load(std::sync::atomic::Ordering::Relaxed) {
                return -1;
            }
            return 0;
        }
        let n = (len as usize).min(q.len());
        let dst = unsafe { std::slice::from_raw_parts_mut(buf, n) };
        for (i, slot) in dst.iter_mut().enumerate() {
            *slot = q[i];
        }
        q.drain(..n);
        return n as i32;
    }
    -1
}

/// How many server→game bytes are queued right now.
#[unsafe(no_mangle)]
pub extern "C" fn nl_pipe_pending(id: u32) -> u32 {
    let map = pipes().lock().unwrap();
    if let Some(p) = map.get(&id) {
        return p.out_q.lock().unwrap().len() as u32;
    }
    0
}

/// Close a pipe from the game side.
#[unsafe(no_mangle)]
pub extern "C" fn nl_pipe_close(id: u32) {
    pipes().lock().unwrap().remove(&id);
}

// --------------------------------------------------------------------------
// FFI — direct HTTP dispatch (no transport at all): loader's MakeRequest hook
// routes straight into the axum router.
// --------------------------------------------------------------------------

static HTTP_ROUTER: OnceLock<Mutex<Option<axum::Router>>> = OnceLock::new();

async fn http_dispatch(path: &str) -> Option<(u16, Vec<u8>)> {
    let router = HTTP_ROUTER.get_or_init(|| Mutex::new(None)).lock().unwrap().clone()?;
    use http_body_util::BodyExt;
    use tower::ServiceExt;
    let uri: axum::http::Uri = path.parse().ok()?;
    let req = axum::http::Request::builder()
        .method("GET")
        .uri(uri)
        .body(axum::body::Body::empty())
        .ok()?;
    let resp = router.oneshot(req).await.ok()?;
    let status = resp.status().as_u16();
    let body = resp.into_body().collect().await.ok()?.to_bytes().to_vec();
    Some((status, body))
}

static RT_HANDLE: OnceLock<tokio::runtime::Handle> = OnceLock::new();

/// blocking wrapper callable from any thread
fn http_dispatch_blocking(path: &str) -> Option<(u16, Vec<u8>)> {
    let handle = RT_HANDLE.get()?.clone();
    let path = path.to_string();
    let (tx, rx) = std::sync::mpsc::channel();
    handle.spawn(async move {
        let _ = tx.send(http_dispatch(&path).await);
    });
    rx.recv().ok().flatten()
}

/// Route an HTTP GET into the embedded router. Writes response body into a
/// malloc'd buffer: returns pointer, or null. *out_len receives length,
/// *out_status the HTTP status. Free with nl_http_free.
#[unsafe(no_mangle)]
pub extern "C" fn nl_http_get(path: *const c_char, out_len: *mut u32, out_status: *mut u32) -> *mut u8 {
    if path.is_null() {
        return std::ptr::null_mut();
    }
    let p = unsafe { CStr::from_ptr(path) }.to_string_lossy().to_string();
    match http_dispatch_blocking(&p) {
        Some((status, body)) => {
            unsafe {
                if !out_len.is_null() {
                    *out_len = body.len() as u32;
                }
                if !out_status.is_null() {
                    *out_status = status as u32;
                }
            }
            if body.is_empty() {
                return std::ptr::null_mut();
            }
            let mut v = body.into_boxed_slice();
            let ptr = v.as_mut_ptr();
            std::mem::forget(v);
            ptr
        }
        None => std::ptr::null_mut(),
    }
}

/// Free a buffer returned by nl_http_get.
#[unsafe(no_mangle)]
pub extern "C" fn nl_http_free(ptr: *mut u8, len: u32) {
    if !ptr.is_null() {
        unsafe {
            drop(Box::from_raw(std::slice::from_raw_parts_mut(ptr, len as usize)));
        }
    }
}

// --------------------------------------------------------------------------
// Embedded startup
// --------------------------------------------------------------------------

fn init_embedded_tracing(log_dir: &str) {
    use tracing_subscriber::EnvFilter;
    let path = Path::new(log_dir);
    let _ = std::fs::create_dir_all(path);
    if let Ok(file) = std::fs::File::create(path.join("server.log")) {
        let file = std::sync::Arc::new(file);
        let _ = tracing_subscriber::fmt()
            .without_time()
            .with_target(false)
            .with_ansi(false)
            .with_env_filter(
                EnvFilter::try_from_default_env().unwrap_or_else(|_| EnvFilter::new("info")),
            )
            .with_writer(move || file.try_clone().expect("log file clone"))
            .try_init();
    }
}

#[derive(Clone, Copy)]
enum EmbeddedTransport {
    Memory,
    Loopback,
}

fn start_embedded_backend(cloud_dir: *const c_char, transport: EmbeddedTransport) -> i32 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if SERVER_START_ATTEMPTED
            .compare_exchange(false, true, AtomicOrdering::AcqRel, AtomicOrdering::Acquire)
            .is_err()
        {
            set_server_error("The embedded server has already been started in this process.".to_string());
            return -4;
        }
        SERVER_STOP_REQUESTED.store(false, AtomicOrdering::Release);
        SERVER_EXITED.store(false, AtomicOrdering::Release);
        set_server_error(String::new());

        let dir = if cloud_dir.is_null() {
            None
        } else {
            unsafe { Some(CStr::from_ptr(cloud_dir).to_string_lossy().to_string()) }
        };
        if let Some(ref dir) = dir {
            if dir.is_empty() {
                SERVER_EXITED.store(true, AtomicOrdering::Release);
                set_server_error("The cloud directory path is empty.".to_string());
                return -7;
            }
            if CLOUD_PATH_OVERRIDE.set(PathBuf::from(dir)).is_err() {
                SERVER_EXITED.store(true, AtomicOrdering::Release);
                set_server_error("The server storage path was already initialized.".to_string());
                return -7;
            }
            init_embedded_tracing(dir);
        }

        let runtime = match tokio::runtime::Builder::new_multi_thread()
            .enable_all()
            .thread_name("nl-server")
            .build()
        {
            Ok(runtime) => runtime,
            Err(error) => {
                SERVER_EXITED.store(true, AtomicOrdering::Release);
                set_server_error(format!("failed to create Tokio runtime: {error}"));
                return -1;
            }
        };
        let _ = RT_HANDLE.set(runtime.handle().clone());

        let (startup_sender, startup_receiver) = match transport {
            EmbeddedTransport::Memory => (None, None),
            EmbeddedTransport::Loopback => {
                let (sender, receiver) = std::sync::mpsc::sync_channel(1);
                (Some(sender), Some(receiver))
            }
        };
        let panic_sender = startup_sender.clone();
        let thread = match std::thread::Builder::new()
            .name("nl-server-main".into())
            .spawn(move || {
                let result = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                    match transport {
                        EmbeddedTransport::Memory => runtime.block_on(run_embedded()),
                        EmbeddedTransport::Loopback => {
                            runtime.block_on(run_embedded_loopback(
                                startup_sender.expect("loopback startup channel missing"),
                            ));
                        }
                    }
                }));

                if result.is_err() {
                    let message = "the embedded Rust server panicked".to_string();
                    set_server_error(message.clone());
                    if let Some(sender) = panic_sender {
                        let _ = sender.send(Err(message));
                    }
                }
                SERVER_EXITED.store(true, AtomicOrdering::Release);
            })
        {
            Ok(thread) => thread,
            Err(error) => {
                SERVER_EXITED.store(true, AtomicOrdering::Release);
                set_server_error(format!("failed to spawn Rust server thread: {error}"));
                return -2;
            }
        };

        let thread_slot = SERVER_THREAD.get_or_init(|| Mutex::new(None));
        *thread_slot
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner()) = Some(thread);

        let Some(receiver) = startup_receiver else {
            return 0;
        };
        match receiver.recv_timeout(std::time::Duration::from_secs(60)) {
            Ok(Ok(())) => 0,
            Ok(Err(error)) => {
                set_server_error(error);
                -5
            }
            Err(std::sync::mpsc::RecvTimeoutError::Timeout) => {
                set_server_error("timed out waiting for the embedded server to bind both local ports".to_string());
                nl_server_stop();
                -6
            }
            Err(std::sync::mpsc::RecvTimeoutError::Disconnected) => {
                if SERVER_EXITED.load(AtomicOrdering::Acquire) {
                    set_server_error("the embedded server exited before it became ready".to_string());
                } else {
                    set_server_error("the embedded server startup channel was disconnected".to_string());
                }
                nl_server_stop();
                -5
            }
        }
    }))
    .unwrap_or_else(|_| {
        SERVER_EXITED.store(true, AtomicOrdering::Release);
        set_server_error("panic while starting the embedded Rust server".to_string());
        -3
    })
}

/// Start the in-memory variant of the embedded backend. This preserves the
/// original pipe/direct-dispatch FFI for integrations that use it.
#[unsafe(no_mangle)]
pub extern "C" fn nl_server_start(cloud_dir: *const c_char) -> i32 {
    start_embedded_backend(cloud_dir, EmbeddedTransport::Memory)
}

/// Start the loopback variant used by the C++ DLL. Returns only after both
/// 127.0.0.1:30030 and 127.0.0.1:30031 are bound, or returns a negative error.
/// `cloud_dir` is UTF-8 and may be NULL; the DLL passes `<CS:GO install>\\nl`.
#[unsafe(no_mangle)]
pub extern "C" fn nl_server_start_loopback(cloud_dir: *const c_char) -> i32 {
    start_embedded_backend(cloud_dir, EmbeddedTransport::Loopback)
}

/// Copy the last startup/runtime error into a caller-owned UTF-8 buffer. The
/// return value is the number of bytes copied, excluding the trailing NUL.
#[unsafe(no_mangle)]
pub extern "C" fn nl_server_last_error(buffer: *mut c_char, capacity: u32) -> u32 {
    if buffer.is_null() || capacity == 0 {
        return 0;
    }
    let error = LAST_SERVER_ERROR
        .get_or_init(|| Mutex::new(String::new()))
        .lock()
        .unwrap_or_else(|poisoned| poisoned.into_inner());
    let copied = error.len().min(capacity.saturating_sub(1) as usize);
    unsafe {
        std::ptr::copy_nonoverlapping(error.as_ptr(), buffer.cast::<u8>(), copied);
        *buffer.add(copied) = 0;
    }
    copied as u32
}

/// Same initialization as run(), but the websocket router is served over
/// in-memory pipes and HTTP can be called through nl_http_get.
pub async fn run_embedded() {
    let _ = rustls::crypto::ring::default_provider().install_default();
    let (shutdown_tx, _startup_shutdown_rx) = watch::channel(false);
    let _ = SHUTDOWN_TX.set(shutdown_tx.clone());
    if SERVER_STOP_REQUESTED.load(AtomicOrdering::Acquire) {
        let _ = shutdown_tx.send(true);
    }

    let state = match initialize_app_state(shutdown_tx).await {
        Ok(state) => state,
        Err(error) => {
            set_server_error(format!("server initialization failed: {error:#}"));
            tracing::error!("server initialization failed: {error:#}");
            return;
        }
    };

    if SERVER_STOP_REQUESTED.load(AtomicOrdering::Acquire) {
        let _ = state.shutdown_tx.send(true);
    }

    let http_router = http::router(state.clone());
    {
        let slot = HTTP_ROUTER.get_or_init(|| Mutex::new(None));
        *slot.lock().unwrap_or_else(|poisoned| poisoned.into_inner()) = Some(http_router);
    }

    let shutdown_watch = state.shutdown_tx.subscribe();
    tokio::spawn(watch_content_dirs(state.clone(), shutdown_watch));
    serve_pipes(state).await;
}

async fn run_embedded_loopback(
    startup: std::sync::mpsc::SyncSender<Result<(), String>>,
) {
    let _ = rustls::crypto::ring::default_provider().install_default();
    let (shutdown_tx, mut startup_shutdown_rx) = watch::channel(false);
    let _ = SHUTDOWN_TX.set(shutdown_tx.clone());
    if SERVER_STOP_REQUESTED.load(AtomicOrdering::Acquire) {
        let _ = shutdown_tx.send(true);
    }

    let state = match initialize_app_state(shutdown_tx).await {
        Ok(state) => state,
        Err(error) => {
            let message = format!("server initialization failed: {error:#}");
            set_server_error(message.clone());
            let _ = startup.send(Err(message));
            tracing::error!("server initialization failed: {error:#}");
            return;
        }
    };

    let http_router = http::router(state.clone());
    {
        let slot = HTTP_ROUTER.get_or_init(|| Mutex::new(None));
        *slot.lock().unwrap_or_else(|poisoned| poisoned.into_inner()) = Some(http_router);
    }

    if SERVER_STOP_REQUESTED.load(AtomicOrdering::Acquire) {
        let _ = state.shutdown_tx.send(true);
    }
    if *startup_shutdown_rx.borrow() {
        let message = "server startup was cancelled".to_string();
        set_server_error(message.clone());
        let _ = startup.send(Err(message));
        return;
    }

    let watcher_shutdown = state.shutdown_tx.subscribe();
    tokio::spawn(watch_content_dirs(state.clone(), watcher_shutdown));
    if let Err(error) = boot_servers(state, Some(startup), true).await {
        tracing::error!("embedded TCP server failed: {error:#}");
    }
    // Keep a receiver alive through initialization and listener binding so a
    // stop signal sent before the runtime subscribes cannot be lost.
    drop(startup_shutdown_rx);
}

/// Request graceful shutdown. This only signals the runtime and is safe to call
/// from atexit; callers that need to wait should use nl_server_wait_stopped
/// from a normal worker thread, never from DllMain.
#[unsafe(no_mangle)]
pub extern "C" fn nl_server_stop() {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        SERVER_STOP_REQUESTED.store(true, AtomicOrdering::Release);
        if let Some(sender) = SHUTDOWN_TX.get() {
            let _ = sender.send(true);
        }
    }));
}

/// Wait for the background runtime to exit. Returns 0 when stopped, 1 on
/// timeout, or -1 if no server thread was started. Do not call from DllMain.
#[unsafe(no_mangle)]
pub extern "C" fn nl_server_wait_stopped(timeout_ms: u32) -> i32 {
    if !SERVER_START_ATTEMPTED.load(AtomicOrdering::Acquire) {
        return -1;
    }

    let deadline = std::time::Instant::now()
        + std::time::Duration::from_millis(timeout_ms as u64);
    loop {
        let finished = SERVER_THREAD
            .get()
            .map(|slot| {
                slot.lock()
                    .unwrap_or_else(|poisoned| poisoned.into_inner())
                    .as_ref()
                    .map(|thread| thread.is_finished())
                    .unwrap_or_else(|| SERVER_EXITED.load(AtomicOrdering::Acquire))
            })
            .unwrap_or_else(|| SERVER_EXITED.load(AtomicOrdering::Acquire));
        if finished {
            break;
        }

        let now = std::time::Instant::now();
        if now >= deadline {
            return 1;
        }
        std::thread::sleep(
            deadline
                .saturating_duration_since(now)
                .min(std::time::Duration::from_millis(10)),
        );
    }

    if let Some(slot) = SERVER_THREAD.get() {
        if let Some(thread) = slot
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner())
            .take()
        {
            if thread.thread().id() != std::thread::current().id() {
                let _ = thread.join();
            }
        }
    }
    0
}
