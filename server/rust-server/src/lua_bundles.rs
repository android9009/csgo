//! Bundled Lua content that ships with the loader.
//!
//! The cheat keeps its scripts in `<cloud>/scripts`; the loader drops its own
//! helpers there so they show up in the Lua tab without any manual copying.
//! The same source is exposed as the `shared_esp` library through
//! `libraries/open_source`, so scripts can `require('shared_esp')` as well.

use std::path::Path;

/// Raw source of the shared ESP stealer (library form, self-starting).
pub const SHARED_ESP_SOURCE: &str =
    include_str!("../../../libraries/open_source/shared_esp.lua");

/// Marker written into the generated file; also used to recognise our own copies
/// (a file without it belongs to the user and is never touched).
const SCRIPT_MARKER: &str = "nl-shared-esp";

const SCRIPT_FILE_NAME: &str = "Shared ESP Stealer.lua";

const SCRIPT_HEADER: &str = "\
-- Shared ESP Stealer
-- Installed automatically by the loader - remove it to get rid of the feature.
-- Reads shared ESP data broadcast by other cheats over the voice channel and
-- feeds the decoded positions into the cheat's own ESP. It stays idle unless
-- \"Shared ESP\" is enabled in Visuals > Players.
";

fn marker_version(source: &str) -> Option<u32> {
    let start = source.find(SCRIPT_MARKER)?;
    let rest = source[start + SCRIPT_MARKER.len()..].trim_start();
    let rest = rest.strip_prefix('v')?;
    let digits: String = rest.chars().take_while(|character| character.is_ascii_digit()).collect();
    digits.parse().ok()
}

/// Writes (or refreshes) the bundled scripts inside `<root>/scripts`.
///
/// * a missing file is created,
/// * a file carrying our marker is replaced when the bundled version is newer,
/// * anything else is left alone, so user edits and user scripts survive.
pub async fn install_bundled_scripts(root: &Path) {
    if let Err(error) = install_shared_esp(root).await {
        tracing::warn!("[lua] failed to install bundled scripts: {error}");
    }
}

async fn install_shared_esp(root: &Path) -> std::io::Result<()> {
    let Some(bundled_version) = marker_version(SHARED_ESP_SOURCE) else {
        tracing::warn!("[lua] shared_esp.lua has no version marker, skipping install");
        return Ok(());
    };

    let dir = root.join("scripts");
    if !dir.exists() {
        tokio::fs::create_dir_all(&dir).await?;
    }

    let path = dir.join(SCRIPT_FILE_NAME);

    if let Ok(existing) = tokio::fs::read_to_string(&path).await {
        match marker_version(&existing) {
            Some(installed_version) if installed_version >= bundled_version => {
                tracing::debug!(
                    "[lua] {} already at v{installed_version}",
                    path.display()
                );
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

    let mut content = String::with_capacity(SCRIPT_HEADER.len() + SHARED_ESP_SOURCE.len() + 2);
    content.push_str(SCRIPT_HEADER);
    content.push_str(SHARED_ESP_SOURCE);
    if !content.ends_with('\n') {
        content.push('\n');
    }

    tokio::fs::write(&path, content).await?;
    tracing::info!("[lua] installed {} (v{bundled_version})", path.display());
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::{marker_version, SHARED_ESP_SOURCE};

    #[test]
    fn bundled_source_declares_a_version() {
        assert!(marker_version(SHARED_ESP_SOURCE).is_some());
    }

    #[test]
    fn foreign_files_have_no_version() {
        assert_eq!(marker_version("-- my own script"), None);
    }

    #[test]
    fn version_is_read_from_the_header() {
        assert_eq!(marker_version("-- [[nl-shared-esp v7]]\nreturn {}"), Some(7));
    }
}
