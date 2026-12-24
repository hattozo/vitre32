#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Fills Base/Res/Icons/Vitre32/cursors from a SerenityOS source tree.

    ImportSerenityCursors.py path/to/serenity

Writes SerenityOS's default cursors as an Xcursor theme, which is what every
toolkit on Wayland and X11 reads, in their own size and in double size. Needs
ImageMagick to read the images.
"""
import re
import struct
import subprocess
import sys
from pathlib import Path

# The size that programs ask for by default. The images differ in theirs, so
# it only serves to tell the two scales apart.
NOMINAL_SIZE = 24

# SerenityOS's name, then the names of the CSS and cursor-shape-v1 cursors and
# of the older X11 ones. As far as LibWeb's EventHandler.cpp maps CSS cursors,
# this does the same.
NAMES = {
    "Arrow": "default left_ptr arrow top_left_arrow context-menu left-arrow",
    "ResizeH": "ew-resize e-resize w-resize size_hor sb_h_double_arrow h_double_arrow left_side right_side",
    "ResizeV": "ns-resize n-resize s-resize size_ver sb_v_double_arrow v_double_arrow top_side bottom_side",
    "ResizeDTLBR": "nwse-resize nw-resize se-resize size_fdiag bd_double_arrow top_left_corner bottom_right_corner",
    "ResizeDBLTR": "nesw-resize ne-resize sw-resize size_bdiag fd_double_arrow top_right_corner bottom_left_corner",
    "ResizeColumn": "col-resize split_h",
    "ResizeRow": "row-resize split_v",
    "IBeam": "text vertical-text xterm ibeam",
    "Disallowed": "not-allowed no-drop dnd-no-drop forbidden crossed_circle circle",
    "Move": "move all-scroll all-resize fleur size_all",
    "Hand": "pointer hand hand1 hand2 pointing_hand",
    "Help": "help question_arrow whats_this left_ptr_help",
    "Drag": "grabbing grab closedhand openhand dnd-none dnd-move",
    "DragCopy": "copy alias link dnd-copy dnd-link dnd-ask",
    "Wait": "wait progress watch left_ptr_watch half-busy",
    "Crosshair": "crosshair cell cross tcross plus",
    "Eyedropper": "color-picker",
    "Zoom": "zoom-in zoom-out",
}


def read_image(path):
    """Returns the width, the height and the rows of RGBA pixels."""
    size = subprocess.run(["magick", "identify", "-format", "%w %h", path], check=True, capture_output=True, text=True)
    width, height = map(int, size.stdout.split())
    data = subprocess.run(["magick", path, "-depth", "8", "rgba:-"], check=True, capture_output=True).stdout
    pixels = list(struct.iter_unpack("4B", data))
    return width, height, [pixels[y * width : (y + 1) * width] for y in range(height)]


def double(image):
    width, height, rows = image
    return 2 * width, 2 * height, [[p for p in row for _ in "12"] for row in rows for _ in "12"]


def argb(pixel):
    red, green, blue, alpha = pixel
    red, green, blue = ((c * alpha + 127) // 255 for c in (red, green, blue))
    return struct.pack("<I", alpha << 24 | red << 16 | green << 8 | blue)


def convert(path):
    """Returns the Xcursor file for an image and its "-2x" variant."""
    # The name tells the hot spot, the number of frames and their time.
    parameters = {}
    if "." in path.stem:
        parameters = {key: int(value) for key, value in re.findall(r"([a-z])(\d+)", path.stem.rsplit(".", 1)[1])}
    frames = parameters.get("f", 1)
    delay = parameters.get("t", 0)

    normal = read_image(path)
    large = path.with_name(path.stem + "-2x.png")
    hot_x = parameters.get("x", normal[0] // frames // 2)
    hot_y = parameters.get("y", normal[1] // 2)

    chunks = []
    for scale, (width, height, rows) in ((1, normal), (2, read_image(large) if large.exists() else double(normal))):
        width //= frames
        for frame in range(frames):
            header = struct.pack("<9I", 36, 0xFFFD0002, NOMINAL_SIZE * scale, 1, width, height, hot_x * scale, hot_y * scale, delay)
            pixels = b"".join(argb(p) for row in rows for p in row[frame * width : (frame + 1) * width])
            chunks.append((NOMINAL_SIZE * scale, header + pixels))

    position = 16 + 12 * len(chunks)
    contents = b""
    for size, chunk in chunks:
        contents += struct.pack("<3I", 0xFFFD0002, size, position)
        position += len(chunk)
    return b"Xcur" + struct.pack("<3I", 16, 0x10000, len(chunks)) + contents + b"".join(chunk for _, chunk in chunks)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    source = Path(sys.argv[1]) / "Base/res/cursor-themes/Default"
    target = Path(__file__).resolve().parent.parent / "Base/Res/Icons/Vitre32/cursors"
    target.mkdir(parents=True, exist_ok=True)
    files = dict(line.strip().split("=", 1) for line in (source / "Config.ini").read_text().splitlines() if "=" in line)
    for cursor, names in NAMES.items():
        first, *others = names.split()
        (target / first).write_bytes(convert(source / files[cursor]))
        for name in others:
            (target / name).unlink(missing_ok=True)
            (target / name).symlink_to(first)


main()
