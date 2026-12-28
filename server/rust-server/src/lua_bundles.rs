//! Cleanup of the Lua scripts older builds of this loader dropped into
//! `<root>/scripts`.
//!
//! Nothing is installed into the cheat's script folder any more. The shared ESP
//! stealer is native (`neverlose/shared_esp.cpp`), the lag record and animating
//! libraries are plain libraries resolved through `libraries/open_source`, and
//! the menu dumper is a standalone script that lives in `lua/dumper.lua` and is
//! not embedded into the build at all.

use std::path::Path;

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
