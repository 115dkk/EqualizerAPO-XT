"""Build the application icons (.ico) from their SVG sources.

Run from the repository root:  python tools/build_app_icons.py

Needs Python 3 with Pillow and `rsvg-convert` (librsvg) on PATH. This is a
developer tool; nothing in the build runs it, and the generated .ico files are
committed. docs/icons.md has the design rules the SVG sources follow.

Each icon has three sources: <name>-16.svg drawn on the 16 px grid,
<name>-24.svg drawn for 20 and 24 px, and <name>.svg for 30 px and up.
Frames up to 64 px are stored as 32-bit BMP with an AND mask, the 256 px frame
as PNG, the layout Windows Explorer, rc.exe and Qt's ICO reader all accept.
"""

import io
import shutil
import struct
import subprocess
import sys
from pathlib import Path

from PIL import Image

FRAMES = (16, 20, 24, 30, 32, 36, 40, 48, 64, 256)
ICONS = (
    Path("Editor/icons/app-icon"),
    Path("DeviceSelector/icons/app-icon"),
)


def source_for(base: Path, size: int) -> Path:
    if size <= 16:
        return base.with_name(base.name + "-16.svg")
    if size <= 24:
        return base.with_name(base.name + "-24.svg")
    return base.with_suffix(".svg")


def render(svg: Path, size: int) -> Image.Image:
    png = subprocess.run(
        ["rsvg-convert", "-w", str(size), "-h", str(size), str(svg)],
        check=True, capture_output=True).stdout
    return Image.open(io.BytesIO(png)).convert("RGBA")


def bmp_frame(image: Image.Image) -> bytes:
    w, h = image.size
    header = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    pixels = image.load()
    xor = bytearray()
    mask = bytearray()
    mask_stride = ((w + 31) // 32) * 4
    for y in range(h - 1, -1, -1):
        row_mask = bytearray(mask_stride)
        for x in range(w):
            r, g, b, a = pixels[x, y]
            xor += bytes((b, g, r, a))
            if a == 0:
                row_mask[x // 8] |= 0x80 >> (x % 8)
        mask += row_mask
    return header + bytes(xor) + bytes(mask)


def png_frame(image: Image.Image) -> bytes:
    out = io.BytesIO()
    image.save(out, format="PNG", optimize=True)
    return out.getvalue()


def write_ico(path: Path, images: dict) -> None:
    blobs = [(s, bmp_frame(images[s]) if s < 256 else png_frame(images[s])) for s in FRAMES]
    offset = 6 + 16 * len(blobs)
    directory = bytearray()
    data = bytearray()
    for size, blob in blobs:
        dim = 0 if size >= 256 else size
        directory += struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(blob), offset + len(data))
        data += blob
    path.write_bytes(struct.pack("<HHH", 0, 1, len(blobs)) + bytes(directory) + bytes(data))


def main() -> int:
    if shutil.which("rsvg-convert") is None:
        print("rsvg-convert (librsvg) is not on PATH", file=sys.stderr)
        return 1
    for base in ICONS:
        images = {s: render(source_for(base, s), s) for s in FRAMES}
        target = base.with_suffix(".ico")
        write_ico(target, images)
        print(f"{target}: {', '.join(str(s) for s in FRAMES)} px")
    return 0


if __name__ == "__main__":
    sys.exit(main())
