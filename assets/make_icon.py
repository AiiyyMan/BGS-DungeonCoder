"""Draws the icons: assets/dungeoncoder_100.png for the launcher menu and
store/icon.png (256x256) for the app store. Pip, mid-stride.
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
rows = ART.strip().split("\n")


def draw(size, cell, path):
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    ox = (size - len(rows[0]) * cell) // 2
    oy = (size - len(rows) * cell) // 2
    for y, row in enumerate(rows):
        for x, ch in enumerate(row):
            if ch in COLORS:
                for py in range(cell):
                    for px in range(cell):
                        img.putpixel((ox + x * cell + px, oy + y * cell + py),
                                     COLORS[ch] + (255,))
    img.save(path)


draw(100, 4, "assets/dungeoncoder_100.png")
draw(256, 12, "store/icon.png")
