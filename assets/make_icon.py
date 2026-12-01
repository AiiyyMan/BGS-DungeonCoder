"""Draws the launcher icon (assets/cardpop_100.png): Pip's hooded head.
Run from the repository root: python3 assets/make_icon.py"""
from PIL import Image

ART = """
...HHHHHH...
..HHHHHHHHL.
.HHHHHHHHHHL
.HHdSSSSSSSL
.HHdSSSSSSSS
.HHdSSESSESS
.HHdSSESSESS
.HHdSSSSSSSS
..HdsSSSSSs.
OOOOOOOOOOO.
OOoOOOOOOOOO
OOo.TTTTTT..
"""
COLORS = {
    "H": (48, 184, 170), "L": (96, 220, 205), "d": (30, 136, 130),
    "S": (242, 196, 158), "s": (214, 160, 124), "E": (24, 26, 44),
    "O": (245, 150, 50), "o": (200, 110, 30), "T": (30, 136, 130),
}
CELL = 6
rows = ART.strip().split("\n")
img = Image.new("RGBA", (100, 100), (0, 0, 0, 0))
ox = (100 - len(rows[0]) * CELL) // 2
oy = (100 - len(rows) * CELL) // 2
for y, row in enumerate(rows):
    for x, ch in enumerate(row):
        if ch in COLORS:
            for py in range(CELL):
                for px in range(CELL):
                    img.putpixel((ox + x * CELL + px, oy + y * CELL + py),
                                 COLORS[ch] + (255,))
img.save("assets/cardpop_100.png")
