#!/usr/bin/env python3
"""Build loader/res/nl.ico -- the icon of injector.exe.

The mark is the same "NL" the loader draws in its own header: this tool reads
the Inter Black bytes compiled into loader/src/FontsFree.cpp (UI_FONT_BOLD, the
font Theme::fontLogo uses), rasterizes the wordmark, and lays it on a rounded
tile in the loader palette. Nothing is cropped from a screenshot.

    python tools/make_icon.py                       # -> loader/res/nl.ico
    python tools/make_icon.py --text NL --size-gap 0.5
    python tools/make_icon.py --image photo.png     # icon from a picture

Entries 16-128 are stored as 32-bit DIBs and 256 as PNG, which is what Windows
Explorer reads for a downloaded file (PNG-only icons often fall back to the
generic exe glyph until the app is running).

Pure standard library: PNG is decoded/encoded with zlib, glyph outlines come
from tools/wordmark.py.
"""

from __future__ import annotations

import argparse
import struct
import sys
import zlib

sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parent))

import wordmark  # noqa: E402  (local helper module)

ICON_SIZES = (16, 24, 32, 48, 64, 128, 256)

# Loader palette (see loader/src/ui/Theme.h): near-black background, blue accent
# behind the white wordmark, exactly how DrawLogoAndHeader paints "NL".
TILE_TOP = (10, 13, 18)
TILE_BOTTOM = (4, 6, 9)
TEXT_COLOR = (255, 255, 255)
ACCENT_COLOR = (93, 123, 200)
TILE_RADIUS = 0.20  # fraction of the icon edge


# --------------------------------------------------------------------------- png
def _paeth(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    return b if pb <= pc else c


def decode_png(data: bytes) -> tuple[int, int, bytearray]:
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG file")

    width = height = 0
    bit_depth = color_type = 0
    interlace = 0
    idat = bytearray()
    offset = 8
    while offset < len(data):
        (length,) = struct.unpack_from(">I", data, offset)
        kind = data[offset + 4 : offset + 8]
        payload = data[offset + 8 : offset + 8 + length]
        offset += 12 + length
        if kind == b"IHDR":
            width, height, bit_depth, color_type, _, _, interlace = struct.unpack(">IIBBBBB", payload)
        elif kind == b"IDAT":
            idat += payload
        elif kind == b"IEND":
            break

    if bit_depth != 8 or interlace != 0:
        raise ValueError("only 8-bit non-interlaced PNGs are supported")
    channels = {0: 1, 2: 3, 4: 2, 6: 4}.get(color_type)
    if channels is None:
        raise ValueError(f"unsupported PNG color type {color_type}")

    raw = zlib.decompress(bytes(idat))
    stride = width * channels
    out = bytearray(width * height * 4)
    previous = bytearray(stride)

    pos = 0
    for y in range(height):
        filter_type = raw[pos]
        pos += 1
        line = bytearray(raw[pos : pos + stride])
        pos += stride
        for x in range(stride):
            left = line[x - channels] if x >= channels else 0
            up = previous[x]
            up_left = previous[x - channels] if x >= channels else 0
            if filter_type == 0:
                value = line[x]
            elif filter_type == 1:
                value = line[x] + left
            elif filter_type == 2:
                value = line[x] + up
            elif filter_type == 3:
                value = line[x] + ((left + up) >> 1)
            elif filter_type == 4:
                value = line[x] + _paeth(left, up, up_left)
            else:
                raise ValueError(f"unknown PNG filter {filter_type}")
            line[x] = value & 0xFF
        previous = line

        for x in range(width):
            base = x * channels
            if channels == 4:
                r, g, b, a = line[base : base + 4]
            elif channels == 3:
                r, g, b = line[base : base + 3]
                a = 255
            elif channels == 2:
                r = g = b = line[base]
                a = line[base + 1]
            else:
                r = g = b = line[base]
                a = 255
            target = (y * width + x) * 4
            out[target : target + 4] = bytes((r, g, b, a))
    return width, height, out


def encode_png(width: int, height: int, rgba: bytes) -> bytes:
    raw = bytearray()
    for y in range(height):
        raw.append(0)  # filter: none
        start = y * width * 4
        raw += rgba[start : start + width * 4]

    def chunk(kind: bytes, payload: bytes) -> bytes:
        return (
            struct.pack(">I", len(payload))
            + kind
            + payload
            + struct.pack(">I", zlib.crc32(kind + payload) & 0xFFFFFFFF)
        )

    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", header)
        + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
        + chunk(b"IEND", b"")
    )


# ------------------------------------------------------------------------ tile
def tile_coverage(size: int, radius_fraction: float = TILE_RADIUS) -> list[float]:
    """Anti-aliased rounded-square coverage from a signed distance field."""
    radius = max(1.0, size * radius_fraction)
    half = size * 0.5
    inner = half - radius
    out = [0.0] * (size * size)
    for y in range(size):
        dy = abs((y + 0.5) - half) - inner
        for x in range(size):
            dx = abs((x + 0.5) - half) - inner
            qx = dx if dx > 0.0 else 0.0
            qy = dy if dy > 0.0 else 0.0
            distance = (qx * qx + qy * qy) ** 0.5 + min(max(dx, dy), 0.0) - radius
            coverage = 0.5 - distance
            if coverage <= 0.0:
                continue
            out[y * size + x] = 1.0 if coverage >= 1.0 else coverage
    return out


def tile_gradient(size: int) -> list[tuple[int, int, int]]:
    shades = []
    for y in range(size):
        t = y / max(1, size - 1)
        shades.append(tuple(
            int(round(TILE_TOP[channel] + (TILE_BOTTOM[channel] - TILE_TOP[channel]) * t))
            for channel in range(3)
        ))
    return shades


# -------------------------------------------------------------------- wordmark
def wordmark_segments(font: wordmark.TrueType, text: str, size: int, width_limit: float,
                      height_fraction: float):
    contours = wordmark.text_contours(font, text, tracking=font.units_per_em * 0.01)
    if not contours:
        raise ValueError(f"{text!r} has no outlines in this font")

    xs = [x for contour in contours for x, _, _ in contour]
    ys = [y for contour in contours for _, y, _ in contour]
    min_x, max_x = min(xs), max(xs)
    min_y, max_y = min(ys), max(ys)
    box_w = max(1.0, max_x - min_x)
    box_h = max(1.0, max_y - min_y)

    scale = min((size * height_fraction) / box_h, (size * width_limit) / box_w)
    drawn_w = box_w * scale
    drawn_h = box_h * scale
    ox = (size - drawn_w) * 0.5 - min_x * scale
    oy = (size - drawn_h) * 0.5 + max_y * scale

    # Font units are y-up, pixels are y-down.
    shifted = [
        [(x * scale + ox, oy - y * scale, on) for x, y, on in contour] for contour in contours
    ]
    return wordmark.flatten(shifted)


def translate(segments, dx: float, dy: float = 0.0):
    return [(x0 + dx, y0 + dy, x1 + dx, y1 + dy) for x0, y0, x1, y1 in segments]


def render_wordmark(font: wordmark.TrueType, text: str, size: int, width_limit: float,
                    height_fraction: float) -> bytes:
    # Tiny sizes get a slightly bigger mark and no accent copy: the shadow only
    # turns into a violet fringe at 16 px.
    tiny = size <= 24
    if tiny:
        height_fraction *= 1.1
        width_limit = min(0.84, width_limit * 1.12)
    segments = wordmark_segments(font, text, size, width_limit, height_fraction)
    subsamples = 4 if size <= 32 else 8
    # The accent copy behind the mark only reads as a shadow from 48 px up;
    # below that it just smears blue into the strokes.
    shadow = translate(segments, max(1.0, size * 0.022) if size >= 48 else 0.0)
    white = wordmark.rasterize(segments, size, subsamples)
    accent = wordmark.rasterize(shadow, size, subsamples)

    tile = tile_coverage(size)
    gradient = tile_gradient(size)
    out = bytearray(size * size * 4)
    for y in range(size):
        base_color = gradient[y]
        for x in range(size):
            index = y * size + x
            alpha = tile[index]
            if alpha <= 0.0:
                continue
            color = list(base_color)
            accent_alpha = min(1.0, accent[index])
            if accent_alpha > 0.0:
                for channel in range(3):
                    color[channel] = color[channel] * (1.0 - accent_alpha) + ACCENT_COLOR[channel] * accent_alpha
            white_alpha = min(1.0, white[index])
            if white_alpha > 0.0:
                for channel in range(3):
                    color[channel] = color[channel] * (1.0 - white_alpha) + TEXT_COLOR[channel] * white_alpha
            target = index * 4
            out[target] = int(round(color[0]))
            out[target + 1] = int(round(color[1]))
            out[target + 2] = int(round(color[2]))
            out[target + 3] = int(round(alpha * 255.0))
    return bytes(out)


# ------------------------------------------------------------- icon from image
def dominant_color(width: int, height: int, rgba: bytearray) -> tuple[int, int, int]:
    counts: dict[tuple[int, int, int], int] = {}
    for index in range(width * height):
        base = index * 4
        if rgba[base + 3] < 8:
            continue
        key = (rgba[base] & 0xF8, rgba[base + 1] & 0xF8, rgba[base + 2] & 0xF8)
        counts[key] = counts.get(key, 0) + 1
    if not counts:
        return (16, 16, 18)
    key = max(counts, key=counts.get)
    return (key[0] | 4, key[1] | 4, key[2] | 4)


def mask_background(rgba: bytearray, background: tuple[int, int, int], tolerance: int = 28) -> bytearray:
    out = bytearray(rgba)
    for base in range(0, len(out), 4):
        if (
            abs(out[base] - background[0]) <= tolerance
            and abs(out[base + 1] - background[1]) <= tolerance
            and abs(out[base + 2] - background[2]) <= tolerance
        ):
            out[base + 3] = 0
    return out


def trim(width: int, height: int, rgba: bytearray) -> tuple[int, int, int, int]:
    columns = [0] * width
    rows = [0] * height
    for y in range(height):
        for x in range(width):
            alpha = rgba[(y * width + x) * 4 + 3]
            if alpha > 8:
                columns[x] += alpha
                rows[y] += alpha

    def span(totals: list[int]):
        peak = max(totals) if totals else 0
        if peak <= 0:
            return None
        threshold = max(1, int(peak * 0.02))
        first = next((i for i, total in enumerate(totals) if total >= threshold), None)
        last = next((i for i in range(len(totals) - 1, -1, -1) if totals[i] >= threshold), None)
        if first is None or last is None:
            return None
        return first, last

    horizontal = span(columns)
    vertical = span(rows)
    if horizontal is None or vertical is None:
        return 0, 0, width, height
    left, right = horizontal
    top, bottom = vertical
    return left, top, right - left + 1, bottom - top + 1


def sample(width: int, height: int, rgba: bytearray, x: float, y: float) -> tuple[int, int, int, int]:
    x = min(max(x, 0.0), width - 1.0)
    y = min(max(y, 0.0), height - 1.0)
    x0, y0 = int(x), int(y)
    x1, y1 = min(x0 + 1, width - 1), min(y0 + 1, height - 1)
    fx, fy = x - x0, y - y0

    def pixel(px: int, py: int) -> tuple[int, int, int, int]:
        base = (py * width + px) * 4
        return tuple(rgba[base : base + 4])  # type: ignore[return-value]

    p00, p10, p01, p11 = pixel(x0, y0), pixel(x1, y0), pixel(x0, y1), pixel(x1, y1)
    out = []
    for channel in range(4):
        top = p00[channel] * (1 - fx) + p10[channel] * fx
        bottom = p01[channel] * (1 - fx) + p11[channel] * fx
        out.append(int(round(top * (1 - fy) + bottom * fy)))
    return out[0], out[1], out[2], out[3]


def render_square(width: int, height: int, rgba: bytearray, box: tuple[int, int, int, int],
                  size: int, background: tuple[int, int, int] | None) -> bytes:
    left, top, box_w, box_h = box
    scale = (size * 0.74) / max(box_w, box_h)
    drawn_w = box_w * scale
    drawn_h = box_h * scale
    origin_x = (size - drawn_w) / 2.0
    origin_y = (size - drawn_h) / 2.0

    canvas = bytearray(size * size * 4)
    if background is not None:
        for index in range(size * size):
            base = index * 4
            canvas[base : base + 4] = bytes((background[0], background[1], background[2], 255))

    for y in range(size):
        sy = (y - origin_y) / scale
        if sy < 0 or sy >= box_h:
            continue
        for x in range(size):
            sx = (x - origin_x) / scale
            if sx < 0 or sx >= box_w:
                continue
            px = sample(width, height, rgba, left + sx, top + sy)
            if px[3] == 0:
                continue
            target = (y * size + x) * 4
            if background is None:
                canvas[target : target + 4] = bytes(px)
            else:
                alpha = px[3] / 255.0
                for channel in range(3):
                    canvas[target + channel] = int(
                        round(px[channel] * alpha + canvas[target + channel] * (1.0 - alpha))
                    )
    return bytes(canvas)


# ------------------------------------------------------------------------- ico
def dib_entry(size: int, rgba: bytes) -> bytes:
    """32-bit BMP icon image: header + bottom-up BGRA + (empty) AND mask."""
    header = struct.pack(
        "<IiiHHIIiiII", 40, size, size * 2, 1, 32, 0, size * size * 4, 0, 0, 0, 0
    )
    pixels = bytearray()
    for y in range(size - 1, -1, -1):
        row = rgba[y * size * 4 : (y + 1) * size * 4]
        for x in range(size):
            r, g, b, a = row[x * 4 : x * 4 + 4]
            pixels += bytes((b, g, r, a))
    mask_stride = ((size + 31) // 32) * 4
    mask = bytes(mask_stride * size)
    return header + bytes(pixels) + mask


def build_ico(images: list[tuple[int, bytes]]) -> bytes:
    header = struct.pack("<HHH", 0, 1, len(images))
    entries = bytearray()
    payload = bytearray()
    offset = 6 + 16 * len(images)
    for size, blob in images:
        dimension = 0 if size >= 256 else size
        entries += struct.pack("<BBBBHHII", dimension, dimension, 0, 0, 1, 32, len(blob),
                               offset + len(payload))
        payload += blob
    return header + bytes(entries) + bytes(payload)


def build_icon(pixels_for_size) -> bytes:
    images = []
    for size in ICON_SIZES:
        rgba = pixels_for_size(size)
        blob = encode_png(size, size, rgba) if size >= 256 else dib_entry(size, rgba)
        images.append((size, blob))
    return build_ico(images)


# ------------------------------------------------------------------------ main
def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", nargs="?", default="loader/res/nl.ico")
    parser.add_argument("--text", default="NL", help="wordmark to draw (default: NL)")
    parser.add_argument(
        "--font",
        default="loader/src/FontsFree.cpp",
        help="TTF file or C++ source holding the UI_FONT_BOLD byte array",
    )
    parser.add_argument(
        "--image",
        help="build the icon from a picture instead of the wordmark font",
    )
    parser.add_argument(
        "--height-fraction", type=float, default=0.52,
        help="wordmark cap height as a fraction of the icon edge (default: 0.52)",
    )
    parser.add_argument(
        "--width-limit", type=float, default=0.70,
        help="wordmark width cap as a fraction of the icon edge (default: 0.70)",
    )
    parser.add_argument("--preview", help="also write the 256x256 tile as a PNG")
    args = parser.parse_args(argv)

    if args.image:
        try:
            with open(args.image, "rb") as handle:
                width, height, rgba = decode_png(handle.read())
        except (OSError, ValueError) as error:
            print(f"error: cannot read {args.image}: {error}", file=sys.stderr)
            return 2
        background = dominant_color(width, height, rgba)
        mark = mask_background(rgba, background)
        box = trim(width, height, mark)
        if box[2] <= 0 or box[3] <= 0:
            print(f"error: {args.image} is fully transparent", file=sys.stderr)
            return 1
        pixels_for_size = lambda size: render_square(width, height, mark, box, size, background)  # noqa: E731
        note = f"picture {args.image} ({width}x{height})"
    else:
        try:
            font = wordmark.TrueType(wordmark.load_font_bytes(args.font))
        except (OSError, ValueError) as error:
            print(f"error: cannot load the wordmark font: {error}", file=sys.stderr)
            return 2
        pixels_for_size = lambda size: render_wordmark(  # noqa: E731
            font, args.text, size, args.width_limit, args.height_fraction
        )
        note = f'wordmark "{args.text}" from {args.font} (Inter Black, the loader logo font)'

    icon = build_icon(pixels_for_size)
    try:
        with open(args.output, "wb") as handle:
            handle.write(icon)
        if args.preview:
            with open(args.preview, "wb") as handle:
                handle.write(encode_png(256, 256, pixels_for_size(256)))
    except OSError as error:
        print(f"error: cannot write {args.output}: {error}", file=sys.stderr)
        return 2

    print(f"wrote {args.output}: {len(icon)} bytes, sizes {', '.join(str(s) for s in ICON_SIZES)}")
    print(f"  source: {note}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
