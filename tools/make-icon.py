# Draws the app icon (native/res/icon.ico): a white sheet with a turned corner, outlined in black, no tile.
# Needs Pillow. Run from the repo root:  python tools/make-icon.py
import math
from PIL import Image, ImageDraw

INK, PAPER = "#111111", "#ffffff"
UNIT = 8    # drawn on a 256 grid at this magnification, then scaled down

# the smaller the icon, the heavier its lines, so they do not fade: size -> factor
SIZES = {256: 1.0, 64: 1.0, 48: 1.15, 32: 1.4, 24: 1.6, 16: 1.9}


def arc(cx, cy, r, start, end):
    steps = 12
    angles = (math.radians(start + (end - start) * i / steps) for i in range(steps + 1))
    return [(cx + r * math.cos(a), cy + r * math.sin(a)) for a in angles]


# the sheet, clockwise from its top edge, with the corner that is turned over cut off
SHEET = ([(150, 20), (218, 88)] + arc(202, 222, 16, 0, 90) + arc(62, 222, 16, 90, 180)
         + arc(62, 36, 16, 180, 270))
FOLD = [(150, 20)] + arc(164, 74, 14, 180, 90) + [(218, 88)]
TEXT = [(82, 132, 174), (82, 168, 174), (82, 204, 136)]    # left, middle, right of each line


def stroke(draw, points, width):
    scaled = [(x * UNIT, y * UNIT) for x, y in points]
    draw.line(scaled, fill=INK, width=round(width * UNIT), joint="curve")
    r = width * UNIT / 2
    for x, y in (scaled[0], scaled[-1]):
        draw.ellipse((x - r, y - r, x + r, y + r), fill=INK)


def frame(size, heavier):
    image = Image.new("RGBA", (256 * UNIT, 256 * UNIT))
    d = ImageDraw.Draw(image)
    d.polygon([(x * UNIT, y * UNIT) for x, y in SHEET], fill=PAPER)
    # twice over the first edge, so the outline has no seam where it closes
    stroke(d, SHEET + SHEET[:2], 12 * heavier)
    stroke(d, FOLD, 12 * heavier)
    for left, middle, right in TEXT:
        stroke(d, [(left, middle), (right, middle)], 14 * heavier)
    return image.resize((size, size), Image.LANCZOS)


frames = [frame(size, heavier) for size, heavier in SIZES.items()]
frames[0].save("native/res/icon.ico", sizes=[(n, n) for n in SIZES], append_images=frames[1:])
