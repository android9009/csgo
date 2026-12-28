//! Bundled Lua content that ships with the loader.
//!
//! Nothing is dropped into `<cloud>/scripts` any more. The shared ESP stealer is
//! native (`neverlose/shared_esp.cpp`: svc_VoiceData hook, nine per-cheat
//! payload decoders, entity application), and the lag record / animating
//! libraries are plain libraries: `require('lagrecord')` and
//! `require('animating')` resolve them from `libraries/open_source`, which the
//! embedded server serves. Neither of them needs a file in the script folder.
//!
//! What is left is the cleanup: earlier builds installed three scripts there,
//! and they kept showing up in the cheat's Lua tab. Ours are removed again -
//! recognised by the marker our installer wrote into the header - and anything
//! the user wrote himself is never touched.

use std::path::Path;

struct Obsolete {
    marker: &'static str,
    file_name: &'static str,
}

/// Scripts that older builds of this loader put into `<cloud>/scripts`.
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

/// Removes the bundled scripts that earlier builds installed in `<root>/scripts`.
///
/// A file is only deleted when it carries one of our markers, so a script the
/// user wrote (or renamed) with the same file name survives untouched.
pub async fn install_bundled_scripts(root: &Path) {
    let dir = root.join("scripts");

    for entry in OBSOLETE {
        let path = dir.join(entry.file_name);
        let existing = match tokio::fs::read_to_string(&path).await {
            Ok(content) => content,
            Err(_) => continue,
        };

        if !existing.contains(entry.marker) {
            tracing::info!(
                "[lua] {} is not ours, leaving it alone",
                path.display()
            );
            continue;
        }

        match tokio::fs::remove_file(&path).await {
            Ok(()) => tracing::info!("[lua] removed bundled script {}", path.display()),
            Err(error) => tracing::warn!(
                "[lua] failed to remove {}: {error}",
                path.display()
            ),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::marker_version;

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
