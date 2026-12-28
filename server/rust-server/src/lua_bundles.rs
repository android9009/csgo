//! Bundled Lua content that ships with the loader.
//!
//! The cheat keeps its scripts in `<cloud>/scripts`; the loader drops its own
//! helpers there so they show up in the Lua tab without any manual copying.
//! The same sources are exposed as libraries through `libraries/open_source`,
//! so scripts can also `require('shared_esp')`.

use std::path::Path;

struct Bundle {
    marker: &'static str,
    file_name: &'static str,
    header: &'static str,
    source: &'static str,
}

/// Raw source of the shared ESP stealer (library form, starts by itself).
pub const SHARED_ESP_SOURCE: &str =
    include_str!("../../../libraries/open_source/shared_esp.lua");

/// Lag records: simulation time, choke count and origin per record.
pub const LAGRECORD_SOURCE: &str =
    include_str!("../../../libraries/open_source/lagrecord.lua");

/// Animation fix library; it animates enemies at the record origin.
pub const ANIMATING_SOURCE: &str =
    include_str!("../../../libraries/open_source/animating.lua");

const SHARED_ESP_HEADER: &str = "\
-- Shared ESP Stealer
-- Installed automatically by the loader - remove it to get rid of the feature.
-- Reads shared ESP data broadcast by other cheats over the voice channel and
-- feeds the decoded positions into the cheat's own ESP. It runs by itself:
-- there is no checkbox for it in the menu, and it does not depend on the
-- cheat's own shared ESP switch.
";

const LAGRECORD_HEADER: &str = "\
-- Lag records
-- Installed automatically by the loader - remove it to get rid of the feature.
-- Tracks simulation time, choke count and both the old and the new origin of
-- every enemy, newest record first, and exposes select/snapshot/interpolate
-- helpers for the animation fix and for backtrack.
-- With a knife or the taser in hand the selection flips: it takes the deepest
-- record the server still accepts (weapon_policy = 'max_backtrack'), skipping
-- anything that is out of reach or past the unlag window.
-- On top of that it ports the skeet lag compensation guards: brick records (a
-- duplicate snapshot that did not advance the simulation) are never shot, a
-- defensive jump is delayed through DefensiveGuard, and a target with no legal
-- record left is predicted forward instead (plan/select_hittable).
";

const ANIMATING_HEADER: &str = "\
-- Animating (animation fix)
-- Installed automatically by the loader - remove it to get rid of the feature.
-- Library form: it is inert until a script does require('animating'). It hooks
-- CBasePlayer::UpdateClientSideAnimation and, with lag records loaded, animates
-- the model at the origin of the record the ragebot is about to shoot.
";

const BUNDLES: &[Bundle] = &[
    Bundle {
        marker: "nl-shared-esp",
        file_name: "Shared ESP Stealer.lua",
        header: SHARED_ESP_HEADER,
        source: SHARED_ESP_SOURCE,
    },
    Bundle {
        marker: "nl-lagrecord",
        file_name: "Lag Records.lua",
        header: LAGRECORD_HEADER,
        source: LAGRECORD_SOURCE,
    },
    Bundle {
        marker: "nl-animating",
        file_name: "Animating Library.lua",
        header: ANIMATING_HEADER,
        source: ANIMATING_SOURCE,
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
    use super::{ANIMATING_SOURCE, LAGRECORD_SOURCE, SHARED_ESP_SOURCE, marker_version};

    #[test]
    fn bundled_sources_declare_a_version() {
        assert!(marker_version(SHARED_ESP_SOURCE, "nl-shared-esp").is_some());
        assert!(marker_version(LAGRECORD_SOURCE, "nl-lagrecord").is_some());
        assert!(marker_version(ANIMATING_SOURCE, "nl-animating").is_some());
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
