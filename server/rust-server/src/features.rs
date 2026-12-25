//! Loader-owned toggles that both the native menu and Lua scripts need.
//!
//! The value lives in this module, is persisted next to the other state files in
//! the cloud folder, and is exposed three ways:
//!   * `nl_dormant_aimbot_state` / `nl_dormant_aimbot_set` for the DLL,
//!   * `GET|POST /api/dormant_aimbot` for bundled Lua scripts,
//!   * `enabled()` / `set_enabled()` for the rest of the backend.

use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Mutex;

static DORMANT_AIMBOT: AtomicBool = AtomicBool::new(false);
static ROOT: Mutex<Option<PathBuf>> = Mutex::new(None);

const STATE_FILE: &str = "dormant_aimbot.txt";

fn state_path(root: &Path) -> PathBuf {
    root.join(STATE_FILE)
}

/// Loads the persisted value; called once when the backend starts.
pub fn init(root: &Path) {
    if let Ok(mut guard) = ROOT.lock() {
        *guard = Some(root.to_path_buf());
    }
    if let Ok(text) = std::fs::read_to_string(state_path(root)) {
        DORMANT_AIMBOT.store(text.trim() == "1", Ordering::Release);
        tracing::info!(
            "[features] dormant aimbot {} (persisted)",
            if enabled() { "enabled" } else { "disabled" }
        );
    }
}

pub fn enabled() -> bool {
    DORMANT_AIMBOT.load(Ordering::Acquire)
}

pub fn set_enabled(value: bool) {
    if DORMANT_AIMBOT.swap(value, Ordering::AcqRel) == value {
        return;
    }

    let root = ROOT.lock().ok().and_then(|guard| guard.clone());
    if let Some(root) = root {
        let _ = std::fs::write(state_path(&root), if value { "1" } else { "0" });
    }
    tracing::info!("[features] dormant aimbot {}", if value { "on" } else { "off" });
}

/// Read by the DLL (`neverlose/dormant_aimbot.cpp`).
#[unsafe(no_mangle)]
pub extern "C" fn nl_dormant_aimbot_state() -> i32 {
    i32::from(enabled())
}

/// Called by the DLL whenever its own row or a forwarded keybind changes.
#[unsafe(no_mangle)]
pub extern "C" fn nl_dormant_aimbot_set(value: i32) {
    set_enabled(value != 0);
}
