//! Lua content the loader ships with, and the cleanup of what older builds left
//! behind.
//!
//! * `Dumper.lua` is installed into `<root>/scripts`: a one-shot reverse
//!   engineering tool, it walks the native menu tree out of memory and prints
//!   the settings, netvars, cvars and exploit state. It refreshes itself when
//!   the bundled version is newer, exactly like the old bundles did.
//! * The three scripts earlier builds installed (`Shared ESP Stealer.lua`,
//!   `Lag Records.lua`, `Animating Library.lua`) are removed again - the shared
//!   ESP stealer is native, the other two are plain libraries. Only files that
//!   carry our marker are touched, so a script of the user's own with the same
//!   name survives.

use std::path::Path;

struct Bundle {
    marker: &'static str,
    file_name: &'static str,
    header: &'static str,
    source: &'static str,
}

/// Walks the menu tree and dumps settings, netvars, cvars and exploit state.
pub const DUMPER_SOURCE: &str = include_str!("../../../libraries/open_source/dumper.lua");

const DUMPER_HEADER: &str = "\
-- Neverlose dumper
-- Installed by the loader. Dumps the whole native menu tree (hashes, vtables,
-- values, labels), the ragebot paths with their current values, the netvar
-- offsets, the exploit cvars and the exploit/record state. Writes the report
-- into <game>\\nl and prints it to the console. Delete this script when you are
-- done with it.
";

const BUNDLES: &[Bundle] = &[Bundle {
    marker: "nl-dumper",
    file_name: "Dumper.lua",
    header: DUMPER_HEADER,
    source: DUMPER_SOURCE,
}];

struct Obsolete {
    marker: &'static str,
    file_name: &'static str,
}

/// Scripts that older builds of this loader put into `<root>/scripts`.
const OBSOLETE: &[Obsolete] = &[
    Obsolete {
        marker: "nl-shared-esp",
        file_name: "Shared ESP Stealer.lua",
    },
    Obsolete {
        marker: "nl-lagrecord",
        file_name: "Lag Records.lua",
    },
    Obsolete {
        marker: "nl-animating",
        file_name: "Animating Library.lua",
    },
];

fn marker_version(source: &str, marker: &str) -> Option<u32> {
    let start = source.find(marker)?;
    let rest = source[start + marker.len()..].trim_start();
    let rest = rest.strip_prefix('v')?;
    let digits: String = rest
        .chars()
        .take_while(|character| character.is_ascii_digit())
        .collect();
    digits.parse().ok()
}

/// Installs the bundled scripts into `<root>/scripts` and removes the obsolete
/// ones that earlier builds put there.
pub async fn install_bundled_scripts(root: &Path) {
    for bundle in BUNDLES {
        if let Err(error) = install(root, bundle).await {
            tracing::warn!("[lua] failed to install {}: {error}", bundle.file_name);
        }
    }

    remove_obsolete(root).await;
}

async fn install(root: &Path, bundle: &Bundle) -> std::io::Result<()> {
    let Some(bundled_version) = marker_version(bundle.source, bundle.marker) else {
        tracing::warn!("[lua] {} has no version marker, skipping", bundle.file_name);
        return Ok(());
    };

    let dir = root.join("scripts");
    if !dir.exists() {
        tokio::fs::create_dir_all(&dir).await?;
    }

    let path = dir.join(bundle.file_name);

    if let Ok(existing) = tokio::fs::read_to_string(&path).await {
        match marker_version(&existing, bundle.marker) {
            Some(installed_version) if installed_version >= bundled_version => {
                tracing::debug!("[lua] {} already at v{installed_version}", path.display());
                return Ok(());
            }
            Some(installed_version) => {
                tracing::info!(
                    "[lua] refreshing {} (v{installed_version} -> v{bundled_version})",
                    path.display()
                );
            }
            None => {
                // someone else's file with the same name: never overwrite it
                tracing::info!(
                    "[lua] {} exists and is not ours, leaving it untouched",
                    path.display()
                );
                return Ok(());
            }
        }
    }

    let mut content =
        String::with_capacity(bundle.header.len() + bundle.source.len() + 2);
    content.push_str(bundle.header);
    content.push_str(bundle.source);
    if !content.ends_with('\n') {
        content.push('\n');
    }

    tokio::fs::write(&path, content).await?;
    tracing::info!("[lua] installed {} (v{bundled_version})", path.display());
    Ok(())
}

async fn remove_obsolete(root: &Path) {
    let dir = root.join("scripts");

    for entry in OBSOLETE {
        let path = dir.join(entry.file_name);
        let existing = match tokio::fs::read_to_string(&path).await {
            Ok(content) => content,
            Err(_) => continue,
        };

        if !existing.contains(entry.marker) {
            tracing::info!("[lua] {} is not ours, leaving it alone", path.display());
            continue;
        }

        match tokio::fs::remove_file(&path).await {
            Ok(()) => tracing::info!("[lua] removed bundled script {}", path.display()),
            Err(error) => tracing::warn!("[lua] failed to remove {}: {error}", path.display()),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::{marker_version, DUMPER_SOURCE};

    #[test]
    fn dumper_declares_a_version() {
        assert!(marker_version(DUMPER_SOURCE, "nl-dumper").is_some());
    }

    #[test]
    fn foreign_files_have_no_version() {
        assert_eq!(marker_version("-- my own script", "nl-shared-esp"), None);
    }

    #[test]
    fn version_is_read_from_the_header() {
        assert_eq!(
            marker_version("-- [[nl-shared-esp v7]]\nreturn {}", "nl-shared-esp"),
            Some(7)
        );
    }

    #[test]
    fn every_obsolete_entry_can_be_recognised() {
        for entry in super::OBSOLETE {
            let header = format!("-- [[{} v1]]\n", entry.marker);
            assert_eq!(marker_version(&header, entry.marker), Some(1));
        }
    }
}
