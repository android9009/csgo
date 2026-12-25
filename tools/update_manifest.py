#!/usr/bin/env python3
"""Stamp the hash of a freshly built neverlose.dll into versions.json.

The catalog is the only thing that lets the loader download a build, so the
published entry must carry a hash that was computed from the artefact that is
actually committed next to it. Only the fields CI owns are rewritten; names,
refs, paths and every other entry stay untouched.
"""

from __future__ import annotations

import argparse
import datetime
import json
import pathlib
import sys


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", required=True, help="path to versions.json")
    parser.add_argument("--id", required=True, help="version id to stamp")
    parser.add_argument("--sha256", required=True, help="lowercase hex digest of the DLL")
    parser.add_argument("--commit", required=True, help="source commit the build came from")
    parser.add_argument("--ref", default="arena/0a43ddaf-csgo", help="git ref the build came from")
    parser.add_argument("--date", default=None, help="build date (YYYY-MM-DD), defaults to today")
    return parser.parse_args(argv)


def main(argv: list[str]) -> int:
    args = parse_args(argv)

    digest = args.sha256.strip().lower()
    if len(digest) != 64 or any(ch not in "0123456789abcdef" for ch in digest):
        print(f"error: '{args.sha256}' is not a SHA-256 hex digest", file=sys.stderr)
        return 2

    path = pathlib.Path(args.manifest)
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        print(f"error: cannot read {path}: {error}", file=sys.stderr)
        return 2

    versions = data.get("versions")
    if not isinstance(versions, list) or not versions:
        print(f"error: {path} has no versions array", file=sys.stderr)
        return 2

    build_date = args.date or datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d")

    stamped = False
    for entry in versions:
        if not isinstance(entry, dict) or entry.get("id") != args.id:
            continue
        entry["sha256"] = digest
        entry["build_date"] = build_date
        entry["notes"] = (
            f"Built by GitHub Actions from {args.ref} ({args.commit}). "
            "Rust backend embedded in neverlose.dll, cloud storage in <game>\\nl."
        )
        stamped = True

    if not stamped:
        print(
            f"error: no entry with id '{args.id}' in {path}; add it before publishing",
            file=sys.stderr,
        )
        return 1

    path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"stamped {args.id} into {path}: {digest}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
