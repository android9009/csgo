#!/usr/bin/env python3
"""Build the card icons of the injectable cheats: res/neverlose.png, res/skeet.png.

The loader draws a 20 px rounded icon in the top-right corner of every product
card (DrawGameCard in src/ui/Dashboard.cpp). Those used to be game artwork
(CS2 / CS:GO), and the cards are cheats now, so the icons are the two marks
rendered in the loader's own palette: the same near-black tile and blue accent
the header logo and injector.exe icon use.

Glyph outlines come from tools/wordmark.py, which reads the Inter Black bytes
compiled into src/FontsFree.cpp, so nothing here is a cropped screenshot.

    python tools/make_product_icons.py
"""

from __future__ import annotations

import argparse
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import make_icon  # noqa: E402  (tile, png encoder, wordmark renderer)
import wordmark  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parents[1]

# The 20 px card slot is drawn from a 256 px source like the game art it replaces.
SIZE = 256

# (file stem, glyphs, width limit, height fraction of the tile)
MARKS = (
    ("neverlose", "NL", 0.72, 0.34),
    ("skeet", "GS", 0.72, 0.34),
)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out-dir", default=str(ROOT / "loader" / "res"))
    parser.add_argument("--size", type=int, default=SIZE)
    parser.add_argument(
        "--font",
        default=str(ROOT / "loader" / "src" / "FontsFree.cpp"),
        help="TTF file or C++ source holding the UI_FONT_BOLD byte array",
    )
    args = parser.parse_args(argv)

    out_dir = pathlib.Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    try:
        font = wordmark.TrueType(wordmark.load_font_bytes(args.font))
    except Exception as error:  # noqa: BLE001 - reported to the operator
        print(f"error: cannot build the wordmark font: {error}", file=sys.stderr)
        return 2

    for name, text, width_limit, height_fraction in MARKS:
        rgba = make_icon.render_wordmark(font, text, args.size, width_limit, height_fraction)
        target = out_dir / f"{name}.png"
        target.write_bytes(make_icon.encode_png(args.size, args.size, rgba))
        print(f"{target.relative_to(ROOT)}: {target.stat().st_size} bytes ({text})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
