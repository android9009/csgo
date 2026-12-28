#!/usr/bin/env python3
"""Stamp the hashes of the freshly built neverlose.dll and injector.exe.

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

# The changelog area in the loader draws one bullet per line, so the notes are a
# short list of what this build actually contains rather than a paragraph. The
# dots are drawn by the UI; the text stays plain so any client can render it.
DEFAULT_NOTES = (
    "legitbot tab hidden and Direct Shot removed",
    "\"Force Shot\" checkbox in the Ragebot tab: fires at maximum weapon accuracy even if Hit Chance is not met",
    "menu locked to 830x583 px, the resize grips are hidden",
    "\"Unlock menu layout\" checkbox and a blue Reset button in the gear settings",
    "shared ESP stealer: always on, reads the voice-channel shared ESP of other cheats and shows their dormant enemies",
    "lag records rebuilt after the reversed skeet lagcomp: unlag time window per record, per-pair discontinuity instead of whole-ring wipes, window selection by requested tick, networked origins and origin interpolation",
    "animation fix is self contained: it only animates at records inside the unlag window, carries the captured layers and pose parameters of every record, swaps them in for the animation update and restores the live pose right after, can take the exact record from the tracker and stays out of the way of backtrack shots",
    "loader: the published manifest is re-read and the raw URLs are cache-busted right before every launch, so a fresh build is never missed",
    "embedded Rust backend inside neverlose.dll",
    "state, settings and logs live in %TEMP%\\nl",
)


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", required=True, help="path to versions.json")
    parser.add_argument("--id", default=None, help="version id to stamp")
    parser.add_argument("--sha256", default=None, help="lowercase hex digest of the DLL")
    parser.add_argument(
        "--injector-sha256",
        default=None,
        help="lowercase hex digest of injector.exe; stamped into the top-level injector block",
    )
    parser.add_argument("--commit", required=True, help="source commit the build came from")
    parser.add_argument(
        "--only-injector",
        action="store_true",
        help="restamp injector.exe alone; the published DLL entry stays untouched "
        "(used by the injector-only build, where no DLL is compiled)",
    )
    parser.add_argument("--ref", default="arena/0a43ddaf-csgo", help="git ref the build came from")
    parser.add_argument("--date", default=None, help="build date (YYYY-MM-DD), defaults to today")
    parser.add_argument(
        "--note",
        action="append",
        default=None,
        help="one changelog bullet, repeatable; defaults to DEFAULT_NOTES",
    )
    return parser.parse_args(argv)


def check_digest(value: str, what: str) -> str | None:
    digest = value.strip().lower()
    if len(digest) != 64 or any(ch not in "0123456789abcdef" for ch in digest):
        print(f"error: '{value}' is not a SHA-256 hex digest ({what})", file=sys.stderr)
        return None
    return digest


def main(argv: list[str]) -> int:
    args = parse_args(argv)

    if args.only_injector:
        if args.injector_sha256 is None:
            print("error: --only-injector needs --injector-sha256", file=sys.stderr)
            return 2
    elif args.id is None or args.sha256 is None:
        print("error: --id and --sha256 are required (or use --only-injector)", file=sys.stderr)
        return 2

    digest = None
    if not args.only_injector:
        digest = check_digest(args.sha256, "neverlose.dll")
        if digest is None:
            return 2

    injector_digest = None
    if args.injector_sha256 is not None:
        injector_digest = check_digest(args.injector_sha256, "injector.exe")
        if injector_digest is None:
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

    stamped = args.only_injector  # nothing to stamp in the version list
    for entry in versions:
        if not isinstance(entry, dict) or entry.get("id") != args.id:
            continue
        entry["sha256"] = digest
        entry["build_date"] = build_date
        bullets = args.note if args.note else list(DEFAULT_NOTES)
        # One bullet per line; the loader renders each of them with a dot.
        entry["notes"] = "\n".join(f"\u00b7 {bullet.strip()}" for bullet in bullets)
        stamped = True

    if not stamped:
        print(
            f"error: no entry with id '{args.id}' in {path}; add it before publishing",
            file=sys.stderr,
        )
        return 1

    if injector_digest is not None:
        # The loader lives in the same published folder; recording its hash lets
        # a future self-update verify what it downloaded.
        injector = data.get("injector")
        if not isinstance(injector, dict):
            injector = {}
        injector.setdefault("path", "injector.exe")
        injector["sha256"] = injector_digest
        data["injector"] = injector

    path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    if digest is not None:
        print(f"stamped {args.id} into {path}: {digest}")
    if injector_digest is not None:
        print(f"stamped injector.exe into {path}: {injector_digest}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
