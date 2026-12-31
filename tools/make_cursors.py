#!/usr/bin/env python3
"""Draws the PeblixOS cursor theme. Run from the repo root; output is committed."""
import math, os, struct
from PIL import Image, ImageDraw

OUT = 'rootfs/usr/share/icons/peblix'
INK, RIM = (43, 52, 56, 255), (212, 250, 253, 255)
S = 8  # supersampling

# name: (shapes on a 24x24 grid, hotspot, other names apps ask for)
ARROW = [[(4, 3), (19.5, 11), (12.5, 12.8), (9, 20)]]
IBEAM = [[(8, 3.5), (16, 3.5), (16, 5.5), (13, 5.5), (13, 18.5), (16, 18.5), (16, 20.5),
          (8, 20.5), (8, 18.5), (11, 18.5), (11, 5.5), (8, 5.5)]]
MOVE = [[(12, 2), (16, 7), (13.2, 7), (13.2, 10.8), (17, 10.8), (17, 8), (22, 12), (17, 16),
         (17, 13.2), (13.2, 13.2), (13.2, 17), (16, 17), (12, 22), (8, 17), (10.8, 17),
         (10.8, 13.2), (7, 13.2), (7, 16), (2, 12), (7, 8), (7, 10.8), (10.8, 10.8), (10.8, 7), (8, 7)]]
def turn(deg):
    """A horizontal double arrow rotated around the middle."""
    base = [(2, 12), (7, 7), (7, 10.6), (17, 10.6), (17, 7), (22, 12), (17, 17), (17, 13.4), (7, 13.4), (7, 17)]
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return [[(12 + (x - 12) * c - (y - 12) * s, 12 + (x - 12) * s + (y - 12) * c) for x, y in base]]

CURSORS = {
    'ew-resize': (turn(0), (12, 12), ['e-resize', 'w-resize', 'left_side', 'right_side', 'col-resize', 'sb_h_double_arrow']),
    'ns-resize': (turn(90), (12, 12), ['n-resize', 's-resize', 'top_side', 'bottom_side', 'row-resize', 'sb_v_double_arrow']),
    'nwse-resize': (turn(45), (12, 12), ['nw-resize', 'se-resize', 'top_left_corner', 'bottom_right_corner']),
    'nesw-resize': (turn(-45), (12, 12), ['ne-resize', 'sw-resize', 'top_right_corner', 'bottom_left_corner']),
    'default': (ARROW, (4, 3), ['left_ptr', 'pointer', 'hand2', 'arrow']),
    'text': (IBEAM, (12, 12), ['xterm', 'ibeam']),
    'move': (MOVE, (12, 12), ['fleur', 'grabbing', 'all-scroll']),
}

def draw(shapes, size):
    k = size / 24 * S
    img = Image.new('RGBA', (size * S, size * S))
    d = ImageDraw.Draw(img)
    for width, colour in ((3.6, RIM), (1.4, INK)):  # round-joined strokes give the pebble-soft corners
        for pts in shapes:
            p = [(x * k, y * k) for x, y in pts]
            d.polygon(p, fill=colour)
            d.line(p + p[:2], fill=colour, width=round(width * k), joint='curve')
    return img.resize((size, size), Image.LANCZOS)

def xcursor(shapes, hot):
    chunks = []
    for size in (24, 48):
        r, g, b, a = draw(shapes, size).convert('RGBa').split()  # premultiplied, stored BGRA
        head = struct.pack('<9I', 36, 0xfffd0002, size, 1, size, size,
                           hot[0] * size // 24, hot[1] * size // 24, 0)
        chunks.append((size, head + Image.merge('RGBA', (b, g, r, a)).tobytes()))
    out = struct.pack('<4s3I', b'Xcur', 16, 0x10000, len(chunks))
    pos = 16 + 12 * len(chunks)
    for size, chunk in chunks:
        out += struct.pack('<3I', 0xfffd0002, size, pos)
        pos += len(chunk)
    return out + b''.join(c for _, c in chunks)

os.makedirs(f'{OUT}/cursors', exist_ok=True)
for name, (shapes, hot, aliases) in CURSORS.items():
    data = xcursor(shapes, hot)
    for n in [name] + aliases:  # copies, not symlinks: zips break symlinks
        open(f'{OUT}/cursors/{n}', 'wb').write(data)
open(f'{OUT}/index.theme', 'w').write('[Icon Theme]\nName=peblix\n')
