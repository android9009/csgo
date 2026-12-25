//! Bundled Lua content that ships with the loader.
//!
//! The cheat keeps its scripts in `<cloud>/scripts`; the loader drops its own
//! helpers there so they show up in the Lua tab without any manual copying.
//! The same sources are exposed as libraries through `libraries/open_source`,
//! so scripts can also `require('shared_esp')` / `require('dormant_aimbot')`.

use std::path::Path;

struct Bundle
{
    marker: &'static str,
    file_name: &'static str,
    header: &'static str,
    source: &'static str,
}

/// Raw source of the shared ESP stealer (library form, self-starting).
pub const SHARED_ESP_SOURCE: &str =
    include_str!("../../../libraries/open_source/shared_esp.lua");

/// Raw source of the custom dormant aimbot.
pub const DORMANT_AIMBOT_SOURCE: &str =
    include_str!("../../../libraries/open_source/dormant_aimbot.lua");

const SHARED_ESP_HEADER: &str = "\
-- Shared ESP Stealer
-- Installed automatically by the loader - remove it to get rid of the feature.
-- Reads shared ESP data broadcast by other cheats over the voice channel and
-- feeds the decoded positions into the cheat's own ESP. It stays idle unless
-- \"Shared ESP\" is enabled in Visuals > Players or the custom dormant aimbot
-- row is checked.
";

const DORMANT_AIMBOT_HEADER: &str = "\
-- dormant aimbot
-- Installed automatically by the loader - remove it to get rid of the feature.
-- Custom dormant aimbot; the menu row is spelled in lower case so it is easy
-- to tell it apart from the cheat's own entry. The native checkbox is hidden
-- and pinned to off, its old keybind is forwarded to the lower-case
-- \"dormant aimbot\" row in Aimbot > Ragebot > Main, and this script only aims
-- while that row is checked (state comes from the embedded backend).
";

const BUNDLES: &[Bundle] = &[
    Bundle {
        marker: "nl-shared-esp",
        file_name: "Shared ESP Stealer.lua",
        header: SHARED_ESP_HEADER,
        source: SHARED_ESP_SOURCE,
    },
    Bundle {
        marker: "nl-dormant-aimbot",
        file_name: "Dormant Aimbot.lua",
        header: DORMANT_AIMBOT_HEADER,
        source: DORMANT_AIMBOT_SOURCE,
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

/// Writes (or refreshes) the bundled scripts inside `<root>/scripts`.
///
/// * a missing file is created,
/// * a file carrying our marker is replaced when the bundled version is newer,
/// * anything else is left alone, so user edits and user scripts survive.
pub async fn install_bundled_scripts(root: &Path) {
    for bundle in BUNDLES {
        if let Err(error) = install(root, bundle).await {
            tracing::warn!("[lua] failed to install {}: {error}", bundle.file_name);
        }
    }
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

#[cfg(test)]
mod tests {
    use super::{DORMANT_AIMBOT_SOURCE, SHARED_ESP_SOURCE, marker_version};

    #[test]
    fn bundled_sources_declare_a_version() {
        assert!(marker_version(SHARED_ESP_SOURCE, "nl-shared-esp").is_some());
        assert!(marker_version(DORMANT_AIMBOT_SOURCE, "nl-dormant-aimbot").is_some());
    }

    #[test]
    fn foreign_files_have_no_version() {
        assert_eq!(marker_version("-- my own script", "nl-shared-esp"), None);
    }

    #[test]
    fn version_is_read_from_the_header() {
        assert_eq!(marker_version("-- [[nl-shared-esp v7]]\nreturn {}", "nl-shared-esp"), Some(7));
    }
}
