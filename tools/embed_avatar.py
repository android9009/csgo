#!/usr/bin/env python3
"""Regenerate the avatar blob inside loader/src/Embedded.cpp.

The loader draws the profile picture from a byte array compiled into the
binary, so swapping the picture means rewriting that array. stb_image decodes
whatever the file is (PNG or JPEG), so the raw bytes are embedded as they are.

Usage:
    python tools/embed_avatar.py loader/avatars/user.png
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys

ARRAY_START = "const unsigned char AVATAR_DATA[] = {"


def format_bytes(data: bytes, per_line: int = 16) -> str:
    lines = []
    for offset in range(0, len(data), per_line):
        chunk = data[offset : offset + per_line]
        lines.append("    " + ", ".join(f"0x{byte:02X}" for byte in chunk) + ",")
    return "\n".join(lines)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", help="PNG or JPEG used as the profile picture")
    parser.add_argument(
        "--embedded",
        default="loader/src/Embedded.cpp",
        help="file that holds the AVATAR_DATA array (default: %(default)s)",
    )
    args = parser.parse_args(argv)

    image = pathlib.Path(args.image)
    try:
        data = image.read_bytes()
    except OSError as error:
        print(f"error: cannot read {image}: {error}", file=sys.stderr)
        return 2
    if not data:
        print(f"error: {image} is empty", file=sys.stderr)
        return 2

    target = pathlib.Path(args.embedded)
    try:
        source = target.read_text(encoding="utf-8")
    except OSError as error:
        print(f"error: cannot read {target}: {error}", file=sys.stderr)
        return 2

    start = source.find(ARRAY_START)
    if start < 0:
        print(f"error: {target} has no AVATAR_DATA array", file=sys.stderr)
        return 1
    body_start = start + len(ARRAY_START)
    body_end = source.find("};", body_start)
    if body_end < 0:
        print(f"error: {target} has an unterminated AVATAR_DATA array", file=sys.stderr)
        return 1

    replacement = f"{ARRAY_START}\n{format_bytes(data)}\n"
    target.write_text(source[:start] + replacement + source[body_end:], encoding="utf-8")
    print(f"embedded {image} ({len(data)} bytes) into {target}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
