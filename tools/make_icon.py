#!/usr/bin/env python3
"""Build loader/res/nl.ico from a source PNG.

The loader window and the exe carry the NL mark. Rather than shipping a binary
blob nobody can regenerate, the icon is derived from the PNG in loader/avatars
or any other source image:

    python tools/make_icon.py loader/avatars/icon.png loader/res/nl.ico

Pure standard library: PNG is decoded/encoded with zlib, the mark is trimmed to
its visible pixels and re-rendered centred on a transparent square for every
size Windows asks for (16-256).
"""

from __future__ import annotations

import argparse
import struct
import sys
import zlib

ICON_SIZES = (16, 24, 32, 48, 64, 128, 256)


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
            width, height, bit_depth, color_type, _, _, interlace = struct.unpack(
                ">IIBBBBB", payload
            )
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


# ------------------------------------------------------------------------ scale
def dominant_color(width: int, height: int, rgba: bytearray) -> tuple[int, int, int]:
    """The most common opaque colour: the tile the mark sits on."""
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


def mask_background(
    rgba: bytearray, background: tuple[int, int, int], tolerance: int = 28
) -> bytearray:
    """Clear the flat tile colour so only the mark is left to scale."""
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
    """Bounding box of the mark, ignoring stray hairlines left in the artwork."""
    columns = [0] * width
    rows = [0] * height
    for y in range(height):
        for x in range(width):
            alpha = rgba[(y * width + x) * 4 + 3]
            if alpha > 8:
                columns[x] += alpha
                rows[y] += alpha

    def span(totals: list[int]) -> tuple[int, int] | None:
        peak = max(totals) if totals else 0
        if peak <= 0:
            return None
        threshold = max(1, int(peak * 0.02))
        first = next((i for i, total in enumerate(totals) if total >= threshold), None)
        last = next(
            (i for i in range(len(totals) - 1, -1, -1) if totals[i] >= threshold), None
        )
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


def render_square(
    width: int,
    height: int,
    rgba: bytearray,
    box: tuple[int, int, int, int],
    size: int,
    background: tuple[int, int, int] | None,
) -> bytes:
    left, top, box_w, box_h = box
    # The mark fills ~74% of the tile, leaving room so Windows does not clip it.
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
                # Blend the mark over the tile so anti-aliased edges stay smooth.
                alpha = px[3] / 255.0
                for channel in range(3):
                    canvas[target + channel] = int(
                        round(px[channel] * alpha + canvas[target + channel] * (1.0 - alpha))
                    )
    return bytes(canvas)


# ------------------------------------------------------------------------- ico
def build_ico(images: list[tuple[int, bytes]]) -> bytes:
    header = struct.pack("<HHH", 0, 1, len(images))
    entries = bytearray()
    payload = bytearray()
    offset = 6 + 16 * len(images)
    for size, png in images:
        dimension = 0 if size >= 256 else size
        entries += struct.pack(
            "<BBBBHHII", dimension, dimension, 0, 0, 1, 32, len(png), offset + len(payload)
        )
        payload += png
    return header + bytes(entries) + bytes(payload)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", help="PNG with the mark (transparent background works best)")
    parser.add_argument("output", nargs="?", default="loader/res/nl.ico")
    parser.add_argument(
        "--transparent",
        action="store_true",
        help="keep the tile transparent instead of filling it with the source background",
    )
    args = parser.parse_args(argv)

    try:
        with open(args.source, "rb") as handle:
            data = handle.read()
        width, height, rgba = decode_png(data)
    except (OSError, ValueError) as error:
        print(f"error: cannot read {args.source}: {error}", file=sys.stderr)
        return 2

    background = dominant_color(width, height, rgba)
    # The reference artwork is the mark on a flat tile: drop the tile, keep the
    # mark, then paint the tile colour back as a square canvas.
    mark = mask_background(rgba, background)
    box = trim(width, height, mark)
    if box[2] <= 0 or box[3] <= 0:
        print(f"error: {args.source} is fully transparent", file=sys.stderr)
        return 1

    tile = None if args.transparent else background
    images = []
    for size in ICON_SIZES:
        pixels = render_square(width, height, mark, box, size, tile)
        images.append((size, encode_png(size, size, pixels)))

    ico = build_ico(images)
    try:
        with open(args.output, "wb") as handle:
            handle.write(ico)
    except OSError as error:
        print(f"error: cannot write {args.output}: {error}", file=sys.stderr)
        return 2

    print(
        f"wrote {args.output}: {len(ico)} bytes, sizes {', '.join(str(s) for s in ICON_SIZES)}"
        f" (mark {box[2]}x{box[3]} from {width}x{height})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
