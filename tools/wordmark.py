#!/usr/bin/env python3
"""Tiny TrueType outline reader + anti-aliased scanline rasterizer.

Used by tools/make_icon.py so the app icon can be drawn from the very font the
loader uses for its "NL" wordmark (the Inter Black bytes compiled into
loader/src/FontsFree.cpp), instead of cropping a screenshot.

Supports what a wordmark needs: glyph outlines (simple and composite), glyph
advances/kerning-free layout, quadratic flattening, and a non-zero winding
scanline fill with analytic horizontal coverage and vertical supersampling.

Pure standard library.
"""

from __future__ import annotations

import struct

# ----------------------------------------------------------------------- tables


def load_font_bytes(source: str, symbol: str = "UI_FONT_BOLD") -> bytes:
    """Read a TTF, or extract a byte array compiled into a C++ source file."""
    with open(source, "rb") as handle:
        raw = handle.read()
    if raw[:4] in (b"\x00\x01\x00\x00", b"OTTO", b"true", b"ttcf"):
        return raw

    try:
        text = raw.decode("utf-8", "replace")
    except Exception as error:  # pragma: no cover - defensive
        raise ValueError(f"{source} is neither a font nor C++ source: {error}")

    marker = f"unsigned char {symbol}[]"
    start = text.find(marker)
    if start < 0:
        raise ValueError(f"{source} has no {symbol}[] array")
    body_start = text.find("{", start)
    body_end = text.find("};", body_start)
    if body_start < 0 or body_end < 0:
        raise ValueError(f"{symbol}[] in {source} is malformed")
    body = text[body_start + 1 : body_end]
    out = bytearray()
    for token in body.replace("\n", " ").split(","):
        token = token.strip()
        if not token:
            continue
        out.append(int(token, 0) & 0xFF)
    return bytes(out)


class TrueType:
    def __init__(self, data: bytes):
        if data[:4] not in (b"\x00\x01\x00\x00", b"true"):
            raise ValueError("only TrueType (glyf) outlines are supported")
        self.data = data
        num_tables = struct.unpack_from(">H", data, 4)[0]
        self.tables: dict[str, tuple[int, int]] = {}
        for index in range(num_tables):
            tag, _, offset, length = struct.unpack_from(">4sIII", data, 12 + 16 * index)
            self.tables[tag.decode("latin1")] = (offset, length)

        head = self._table("head")
        self.units_per_em = struct.unpack_from(">H", data, head + 18)[0]
        self.loca_format = struct.unpack_from(">h", data, head + 50)[0]
        self.num_glyphs = struct.unpack_from(">H", data, self._table("maxp") + 4)[0]

        hhea = self._table("hhea")
        self.num_hmetrics = struct.unpack_from(">H", data, hhea + 34)[0]
        self.ascent = struct.unpack_from(">h", data, hhea + 4)[0]
        self.descent = struct.unpack_from(">h", data, hhea + 6)[0]
        self._cmap = self._read_cmap()

    # -- table helpers
    def _table(self, tag: str) -> int:
        return self.tables[tag][0]

    def _read_cmap(self) -> dict[int, int]:
        base = self._table("cmap")
        count = struct.unpack_from(">H", self.data, base + 2)[0]
        subtables = []
        for index in range(count):
            platform, encoding, offset = struct.unpack_from(">HHI", self.data, base + 4 + 8 * index)
            subtables.append((platform, encoding, base + offset))

        mapping: dict[int, int] = {}
        for _platform, _encoding, offset in subtables:
            fmt = struct.unpack_from(">H", self.data, offset)[0]
            if fmt == 4:
                seg_x2 = struct.unpack_from(">H", self.data, offset + 6)[0]
                segments = seg_x2 // 2
                ends = struct.unpack_from(f">{segments}H", self.data, offset + 14)
                starts_at = offset + 16 + segments * 2
                starts = struct.unpack_from(f">{segments}H", self.data, starts_at)
                deltas_at = starts_at + segments * 2
                deltas = struct.unpack_from(f">{segments}h", self.data, deltas_at)
                range_at = deltas_at + segments * 2
                range_offsets = struct.unpack_from(f">{segments}H", self.data, range_at)
                for segment in range(segments):
                    first, last = starts[segment], ends[segment]
                    if first == 0xFFFF or last == 0xFFFF:
                        continue
                    for code in range(first, min(last, 0xFFFE) + 1):
                        if range_offsets[segment] == 0:
                            glyph = (code + deltas[segment]) & 0xFFFF
                        else:
                            address = (range_at + segment * 2 + range_offsets[segment]
                                       + (code - first) * 2)
                            if address + 2 > len(self.data):
                                continue
                            glyph = struct.unpack_from(">H", self.data, address)[0]
                            if glyph:
                                glyph = (glyph + deltas[segment]) & 0xFFFF
                        if glyph:
                            mapping[code] = glyph
            elif fmt == 12:
                groups = struct.unpack_from(">I", self.data, offset + 12)[0]
                for group in range(groups):
                    first, last, start_glyph = struct.unpack_from(
                        ">III", self.data, offset + 16 + 12 * group
                    )
                    for code in range(first, min(last, 0x10FFFF) + 1):
                        mapping[code] = start_glyph + (code - first)
        return mapping

    # -- glyph access
    def glyph_index(self, code: int) -> int:
        return self._cmap.get(code, 0)

    def advance(self, glyph: int) -> int:
        base = self._table("hmtx")
        index = min(glyph, self.num_hmetrics - 1)
        return struct.unpack_from(">H", self.data, base + 4 * index)[0]

    def _glyph_range(self, glyph: int) -> tuple[int, int]:
        loca = self._table("loca")
        if self.loca_format == 0:
            start, end = struct.unpack_from(">HH", self.data, loca + glyph * 2)
        else:
            start, end = struct.unpack_from(">II", self.data, loca + glyph * 4)
        return start, end

    def contours(self, glyph: int) -> list[list[tuple[float, float, bool]]]:
        """Glyph outline as contours of (x, y, on_curve) in font units."""
        glyf = self._table("glyf")
        start, end = self._glyph_range(glyph)
        if end <= start:
            return []
        return self._contours_at(glyf + start, glyf + end)

    def _contours_at(self, begin: int, end: int, depth: int = 0) -> list[list[tuple[float, float, bool]]]:
        data = self.data
        num_contours = struct.unpack_from(">h", data, begin)[0]

        if num_contours < 0:
            return self._composite(begin, depth)

        ends = struct.unpack_from(f">{num_contours}H", data, begin + 10)
        points_total = (ends[-1] + 1) if ends else 0
        cursor = begin + 10 + num_contours * 2
        instruction_length = struct.unpack_from(">H", data, cursor)[0]
        cursor += 2 + instruction_length

        flags = bytearray()
        while len(flags) < points_total:
            flag = data[cursor]
            cursor += 1
            flags.append(flag)
            if flag & 0x08:  # REPEAT
                repeat = data[cursor]
                cursor += 1
                flags.extend([flag] * repeat)

        xs: list[int] = []
        value = 0
        for flag in flags:
            if flag & 0x02:  # X_SHORT
                delta = data[cursor]
                cursor += 1
                value += delta if flag & 0x10 else -delta
            elif not flag & 0x10:  # not SAME_X
                value += struct.unpack_from(">h", data, cursor)[0]
                cursor += 2
            xs.append(value)

        ys: list[int] = []
        value = 0
        for flag in flags:
            if flag & 0x04:  # Y_SHORT
                delta = data[cursor]
                cursor += 1
                value += delta if flag & 0x20 else -delta
            elif not flag & 0x20:  # not SAME_Y
                value += struct.unpack_from(">h", data, cursor)[0]
                cursor += 2
            ys.append(value)

        contours: list[list[tuple[float, float, bool]]] = []
        first = 0
        for last in ends:
            contour = [
                (float(xs[i]), float(ys[i]), bool(flags[i] & 0x01)) for i in range(first, last + 1)
            ]
            if contour:
                contours.append(contour)
            first = last + 1
        return contours

    def _composite(self, begin: int, depth: int) -> list[list[tuple[float, float, bool]]]:
        if depth > 4:
            return []
        data = self.data
        cursor = begin + 10
        out: list[list[tuple[float, float, bool]]] = []
        while True:
            flags, component = struct.unpack_from(">HH", data, cursor)
            cursor += 4
            if flags & 0x0001:  # ARG_1_AND_2_ARE_WORDS
                if flags & 0x0002:
                    dx, dy = struct.unpack_from(">hh", data, cursor)
                else:
                    dx, dy = struct.unpack_from(">HH", data, cursor)
                cursor += 4
            else:
                if flags & 0x0002:
                    dx, dy = struct.unpack_from(">bb", data, cursor)
                else:
                    dx, dy = struct.unpack_from(">BB", data, cursor)
                cursor += 2

            a = d = 1.0
            b = c = 0.0
            if flags & 0x0008:  # WE_HAVE_A_SCALE
                a = d = struct.unpack_from(">h", data, cursor)[0] / 16384.0
                cursor += 2
            elif flags & 0x0040:  # X_AND_Y_SCALE
                a, d = struct.unpack_from(">hh", data, cursor)
                a, d = a / 16384.0, d / 16384.0
                cursor += 4
            elif flags & 0x0080:  # TWO_BY_TWO
                a, b, c, d = struct.unpack_from(">hhhh", data, cursor)
                a, b, c, d = a / 16384.0, b / 16384.0, c / 16384.0, d / 16384.0
                cursor += 8

            glyf = self._table("glyf")
            gstart, gend = self._glyph_range(component)
            if gend > gstart:
                for contour in self._contours_at(glyf + gstart, glyf + gend, depth + 1):
                    out.append([
                        (x * a + y * c + dx, x * b + y * d + dy, on) for x, y, on in contour
                    ])
            if not flags & 0x0020:  # MORE_COMPONENTS
                break
        return out


# -------------------------------------------------------------------- outlines


def text_contours(font: TrueType, text: str, tracking: float = 0.0) -> list[list[tuple[float, float, bool]]]:
    """Outlines for `text`, laid out left to right with optional tracking."""
    pen = 0.0
    out: list[list[tuple[float, float, bool]]] = []
    for character in text:
        glyph = font.glyph_index(ord(character))
        for contour in font.contours(glyph):
            out.append([(x + pen, y, on) for x, y, on in contour])
        pen += font.advance(glyph) + tracking
    return out


def flatten(contours, steps: int = 14) -> list[tuple[float, float, float, float]]:
    """Turn quadratic contours into line segments."""
    segments: list[tuple[float, float, float, float]] = []
    for contour in contours:
        points = list(contour)
        count = len(points)
        if count < 2:
            continue

        # Start on a real on-curve point so every curve is well defined.
        if not points[0][2]:
            if points[-1][2]:
                points = [points[-1]] + points[:-1]
            else:
                mid = ((points[0][0] + points[-1][0]) * 0.5, (points[0][1] + points[-1][1]) * 0.5, True)
                points = [mid] + points

        path: list[tuple[float, float]] = [(points[0][0], points[0][1])]
        index = 1
        current = (points[0][0], points[0][1])
        while index <= len(points):
            point = points[index % len(points)]
            if point[2]:
                path.append((point[0], point[1]))
                current = (point[0], point[1])
                index += 1
            else:
                control = (point[0], point[1])
                following = points[(index + 1) % len(points)]
                if following[2]:
                    target = (following[0], following[1])
                    index += 2
                else:
                    target = ((point[0] + following[0]) * 0.5, (point[1] + following[1]) * 0.5)
                    index += 1
                for step in range(1, steps + 1):
                    t = step / steps
                    mt = 1.0 - t
                    path.append((
                        mt * mt * current[0] + 2 * mt * t * control[0] + t * t * target[0],
                        mt * mt * current[1] + 2 * mt * t * control[1] + t * t * target[1],
                    ))
                current = target

        for position in range(len(path)):
            x0, y0 = path[position]
            x1, y1 = path[(position + 1) % len(path)]
            if y0 != y1 or x0 != x1:
                segments.append((x0, y0, x1, y1))
    return segments


# ------------------------------------------------------------------ rasterizer


def rasterize(
    segments: list[tuple[float, float, float, float]],
    size: int,
    subsamples: int = 4,
) -> list[float]:
    """Coverage in [0,1] per pixel for a non-zero winding fill in a size x size box."""
    coverage = [0.0] * (size * size)
    if not segments:
        return coverage

    for row in range(size):
        diff = [0] * (size + 1)
        edge = [0.0] * size
        for sub in range(subsamples):
            y = row + (sub + 0.5) / subsamples
            crossings: list[tuple[float, int]] = []
            for x0, y0, x1, y1 in segments:
                if (y0 <= y < y1) or (y1 <= y < y0):
                    t = (y - y0) / (y1 - y0)
                    crossings.append((x0 + t * (x1 - x0), 1 if y1 > y0 else -1))
            if not crossings:
                continue
            crossings.sort()
            winding = 0
            span_start = 0.0
            for x, direction in crossings:
                previous = winding
                winding += direction
                if previous == 0 and winding != 0:
                    span_start = x
                elif previous != 0 and winding == 0:
                    add_span(diff, edge, span_start, x, size)

        run = 0
        base = row * size
        for column in range(size):
            run += diff[column]
            value = (run + edge[column]) / subsamples
            if value > 0.0:
                coverage[base + column] = 1.0 if value > 1.0 else value
    return coverage


def add_span(diff: list[int], edge: list[float], start: float, end: float, size: int) -> None:
    if end <= start:
        return
    start = max(start, 0.0)
    end = min(end, float(size))
    if end <= start:
        return
    first = int(start)
    last = int(end)
    if first == last:
        edge[first] += end - start
        return
    edge[first] += (first + 1) - start
    if last < size:
        edge[last] += end - last
    diff[first + 1] += 1
    diff[last] -= 1
