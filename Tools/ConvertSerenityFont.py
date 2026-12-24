#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Converts a SerenityOS bitmap font (.font) to TrueType.

    ConvertSerenityFont.py KaticaRegular10.font Katica-Regular.ttf

Every pixel becomes a square outline. One of them is exactly one screen pixel
at a size of 13 pixels, where the result equals the original bitmap. That is
what Qt makes of 10 points at 96 DPI (13.33), as it rounds.
Only needs Python itself. Characters beyond U+FFFF are left out.
"""
import struct
import sys

PIXEL = 100
UNITS_PER_EM = 13 * PIXEL
# Room around the 10 pixel high glyphs, for comfortable line spacing.
EXTRA_ASCENT = 1
EXTRA_DESCENT = 2


def read_font(path):
    with open(path, "rb") as f:
        data = f.read()
    header = struct.Struct("<4sBBHBBBBBHB32s32s")
    (magic, _, height, mask_size, _, spacing, baseline, _, _, weight, _, _, family) = header.unpack_from(data)
    if magic != b"!Fnt":
        sys.exit(f"{path}: not a SerenityOS font")
    mask = data[header.size:header.size + mask_size]
    blocks = [i * 8 + bit for i, byte in enumerate(mask) for bit in range(8) if byte >> bit & 1]
    rows = header.size + mask_size
    widths = rows + len(blocks) * 256 * 4 * height
    glyphs = {}
    for index, block in enumerate(blocks):
        for low in range(256):
            code = block * 256 + low
            number = index * 256 + low
            width = data[widths + number]
            if width and code < 0xFFFF:
                glyphs[code] = (width, struct.unpack_from(f"<{height}I", data, rows + number * 4 * height))
    return family.rstrip(b"\0").decode(), weight, height, spacing, baseline, glyphs


def rectangles(width, rows):
    """Covers the pixels with few rectangles: runs, merged when they repeat below."""
    done, active = [], {}
    for y, row in enumerate(list(rows) + [0]):
        runs, x = set(), 0
        while x < width:
            if row >> x & 1:
                start = x
                while x < width and row >> x & 1:
                    x += 1
                runs.add((start, x))
            else:
                x += 1
        for run in [r for r in active if r not in runs]:
            done.append((run[0], active.pop(run), run[1], y))
        for run in runs:
            active.setdefault(run, y)
    return done


def outline(width, rows, baseline):
    boxes = rectangles(width, rows)
    if not boxes:
        return b"", (0, 0, 0, 0)
    points = []
    for left, top, right, bottom in boxes:
        up, down = (baseline + 1 - top) * PIXEL, (baseline + 1 - bottom) * PIXEL
        left, right = left * PIXEL, right * PIXEL
        points += [(left, down), (left, up), (right, up), (right, down)]  # clockwise
    xs, ys = [p[0] for p in points], [p[1] for p in points]
    bounds = (min(xs), min(ys), max(xs), max(ys))
    out = struct.pack(">h4h", len(boxes), *bounds)
    out += b"".join(struct.pack(">H", 4 * i + 3) for i in range(len(boxes)))
    out += struct.pack(">H", 0) + b"\x01" * len(points)
    for axis in (xs, ys):
        previous = 0
        for value in axis:
            out += struct.pack(">h", value - previous)
            previous = value
    return out + b"\0" * (-len(out) % 4), bounds


def cmap(codes):
    segments = []
    for glyph, code in enumerate(codes, 1):
        if segments and segments[-1][1] == code - 1:
            segments[-1][1] = code
        else:
            segments.append([code, code, glyph])
    segments.append([0xFFFF, 0xFFFF, 0x10000])  # maps to glyph 1 - 1 = 0
    n = len(segments)
    power = 1
    while power * 2 <= n:
        power *= 2
    body = struct.pack(">4H", n * 2, power * 2, power.bit_length() - 1, (n - power) * 2)
    body += b"".join(struct.pack(">H", s[1]) for s in segments) + b"\0\0"
    body += b"".join(struct.pack(">H", s[0]) for s in segments)
    body += b"".join(struct.pack(">H", (s[2] - s[0]) & 0xFFFF) for s in segments[:-1]) + struct.pack(">H", 1)
    body += b"\0\0" * n
    table = struct.pack(">3H", 4, len(body) + 6, 0) + body
    return struct.pack(">2H", 0, 1) + struct.pack(">2HI", 3, 1, 12) + table


def name_table(strings):
    records, storage = b"", b""
    for identifier, text in sorted(strings.items()):
        raw = text.encode("utf-16-be")
        records += struct.pack(">6H", 3, 1, 0x409, identifier, len(raw), len(storage))
        storage += raw
    return struct.pack(">3H", 0, len(strings), 6 + len(records)) + records + storage


def checksum(data):
    data += b"\0" * (-len(data) % 4)
    return sum(struct.unpack(f">{len(data) // 4}I", data)) & 0xFFFFFFFF


def convert(source, target):
    family, weight, height, spacing, baseline, glyphs = read_font(source)
    codes = sorted(glyphs)
    # Glyph 0 stands for missing characters.
    box = (5, (0, 0b11111, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b11111) + (0,) * (height - 9))
    drawings = [box] + [glyphs[c] for c in codes]

    glyf, loca, metrics, bounds = b"", [0], [], []
    most_points = most_contours = 0
    parts = []
    size = 0
    for width, rows in drawings:
        shape, limits = outline(width, rows, baseline)
        parts.append(shape)
        size += len(shape)
        loca.append(size)
        metrics.append(((width + spacing) * PIXEL, limits[0]))
        if shape:
            contours = struct.unpack_from(">h", shape)[0]
            most_contours = max(most_contours, contours)
            most_points = max(most_points, contours * 4)
            bounds.append(limits)
    glyf = b"".join(parts)
    x_min, y_min = min(b[0] for b in bounds), min(b[1] for b in bounds)
    x_max, y_max = max(b[2] for b in bounds), max(b[3] for b in bounds)
    ascent = (baseline + 1 + EXTRA_ASCENT) * PIXEL
    descent = (height - baseline - 1 + EXTRA_DESCENT) * PIXEL
    bold = weight >= 600
    style = "Bold" if bold else "Regular"
    advances = [m[0] for m in metrics]
    fixed = len({glyphs[c][0] for c in codes if 32 <= c < 127}) == 1

    tables = {
        b"OS/2": struct.pack(">HhHHH10hh10s4I4sHHHhhhHH2I2hHHH", 4, sum(advances) // len(advances), weight, 5, 0,
                             850, 800, 0, 100, 850, 800, 0, 450, 65, 325, 0,
                             bytes([2, 0, 5 if not bold else 8, 9 if fixed else 0] + [0] * 6), 1, 0, 0, 0, b"SERE",
                             0x20 if bold else 0x40, codes[0], codes[-1], ascent, -descent, 0, ascent, descent, 1, 0,
                             6 * PIXEL, 9 * PIXEL, 0, 32, 1),
        b"cmap": cmap(codes),
        b"glyf": glyf,
        b"head": struct.pack(">4I2H2q4h2H3h", 0x10000, 0x10000, 0, 0x5F0F3CF5, 0b1011, UNITS_PER_EM, 0, 0,
                             x_min, y_min, x_max, y_max, 1 if bold else 0, 7, 2, 1, 0),
        b"hhea": struct.pack(">I3hH3h3h4hhH", 0x10000, ascent, -descent, 0, max(advances), x_min, 0, x_max,
                             1, 0, 0, 0, 0, 0, 0, 0, len(metrics)),
        b"hmtx": b"".join(struct.pack(">Hh", *m) for m in metrics),
        b"loca": struct.pack(f">{len(loca)}I", *loca),
        b"maxp": struct.pack(">I14H", 0x10000, len(drawings), most_points, most_contours, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0),
        b"name": name_table({
            0: "Copyright (c) 2018-2026, the SerenityOS developers. BSD 2-Clause License.",
            1: family, 2: style, 3: f"Vitre32 {family} {style}", 4: f"{family} {style}", 5: "Version 1.0",
            6: f"{family}-{style}"}),
        b"post": struct.pack(">IIhhIIIII", 0x30000, 0, -PIXEL, PIXEL, int(fixed), 0, 0, 0, 0),
    }

    count = len(tables)
    header = struct.pack(">I4H", 0x10000, count, 128, 3, count * 16 - 128)
    offset = len(header) + 16 * count
    directory, body, head_at = b"", b"", 0
    for tag, data in sorted(tables.items()):
        if tag == b"head":
            head_at = offset + len(body)
        directory += struct.pack(">4s3I", tag, checksum(data), offset + len(body), len(data))
        body += data + b"\0" * (-len(data) % 4)
    font = bytearray(header + directory + body)
    struct.pack_into(">I", font, head_at + 8, (0xB1B0AFBA - checksum(bytes(font))) & 0xFFFFFFFF)
    with open(target, "wb") as f:
        f.write(font)
    print(f"{target}: {family} {style}, {len(codes)} characters, {len(font) // 1024} KiB")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    convert(sys.argv[1], sys.argv[2])
