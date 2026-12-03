"""Draws the launcher icon (assets/dungeoncoder_100.png): Pip, mid-stride.
Run from the repository root: python3 assets/make_icon.py"""
from PIL import Image

ART = """
......HHHHHHH...
.....HHHHHHHHL..
.....HHdSSSSSL..
.....HHdSSESES..
.....HHdSSESES..
.....HHdSSSSSS..
......HdsSSSs...
OOOOOOOOOOOOO...
.OOOo.OOOOOOO...
......TTTTTTT...
.....HTTTTTTTH..
.....HTTTTTTTH..
.....STTTTTTTS..
......BBBBBBB...
......TTTTTTT...
......PPP.PPP...
.....PPP...PPP..
....PPP.....PPP.
...KKKK.....KKKK
...KKKK.....KKKK
"""
COLORS = {
    "H": (48, 184, 170), "L": (96, 220, 205), "d": (30, 136, 130),
    "S": (204, 150, 108), "s": (172, 118, 80), "E": (24, 26, 44),
    "O": (245, 150, 50), "o": (200, 110, 30), "T": (30, 136, 130),
    "B": (104, 68, 44), "P": (98, 102, 150), "K": (150, 100, 64),
}
CELL = 4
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
img.save("assets/dungeoncoder_100.png")
