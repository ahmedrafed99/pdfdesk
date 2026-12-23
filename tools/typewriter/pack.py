"""Turns the typewriter renders and recordings into the app's resources and layout header.
Run from the repo root:  python tools/typewriter/pack.py [work folder]
The work folder (default native/build/typewriter-work) holds what fetch_assets.py, cut_sounds.py,
render_open.py and render_close.py wrote there: assets/ and out/."""
import json, shutil, sys
from pathlib import Path
from PIL import Image, ImageChops, ImageDraw, ImageEnhance, ImageFilter

ROOT = Path(__file__).resolve().parents[2]
WORK = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "native/build/typewriter-work"
OUT = WORK / "out"
RES = ROOT / "native/res/typewriter"                  # goes with the app
CLASSIC = ROOT / "native/res/typewriter-classic"       # downloaded: run make_addon.py after
HEADER = ROOT / "native/src/typewriter_layout.h"

DESK = 2.6   # as in scene.py and typewriter_scene.cpp

def layout(folder):
    text = (OUT / folder / "layout.js").read_text()
    return json.loads(text[text.index("{"):text.rindex("}") + 1])

def keep(path):
    path.parent.mkdir(parents=True, exist_ok=True)
    return path

def picture(source, target, brighten=1.0, quantize=True):
    """A 256-colour PNG is a third of the size and looks the same on these pictures."""
    im = Image.open(source).convert("RGBA")
    if brighten != 1.0:
        r, g, b, a = im.split()
        rgb = ImageEnhance.Brightness(Image.merge("RGB", (r, g, b))).enhance(brighten)
        im = Image.merge("RGBA", (*rgb.split(), a))
    if quantize:
        im = im.quantize(256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.FLOYDSTEINBERG)
    im.save(keep(target), optimize=True)

def paper():
    """The scanned paper lit from the side so its grain shows, then washed towards white."""
    load = lambda kind: Image.open(WORK / "assets" / f"Paper001_2K-JPG_{kind}.jpg").crop((0, 0, 512, 512))
    x, y, _ = load("NormalGL").convert("RGB").split()
    grain = ImageChops.add(x, y, scale=2)
    grain = ImageEnhance.Contrast(grain).enhance(0.8).point(lambda v: min(255, v + 122))
    sheet = ImageChops.multiply(load("Color").convert("RGB"), Image.merge("RGB", (grain,) * 3))
    sheet = ImageChops.multiply(sheet, Image.new("RGB", sheet.size, (250, 240, 216)))
    Image.blend(sheet, Image.new("RGB", sheet.size, (244, 243, 238)), 0.75).save(keep(RES / "paper.jpg"), quality=92)

def pressed_keys(keys):
    """One small picture for each key held down, cut from the pressed render over the machine."""
    machine = Image.open(OUT / "open/machine.png").convert("RGBA")
    w, h = machine.size
    # the desk picture is DESK times wider, around the same middle: the part of it lying under the machine
    desk = Image.open(OUT / "open/desk.jpg").convert("RGBA")
    edge = [(1 - 1 / DESK) / 2 * side for side in desk.size]
    base = desk.resize((w, h), Image.Resampling.LANCZOS, box=(*edge, desk.width - edge[0], desk.height - edge[1]))
    base = Image.alpha_composite(base, machine)
    pressed = Image.alpha_composite(base, Image.open(OUT / "open/keys-down.png").convert("RGBA"))
    rects = []
    for n, (name, key) in enumerate(keys.items()):
        kx, ky, rx = key["at"][0] * w, key["at"][1] * h, key["rx"] * w
        if name == " ":
            area = (kx - rx - 3, ky - .025 * h, kx + rx + 3, ky + .04 * h)
            shape = lambda d, b: d.rectangle(b, fill=255)
        else:
            cy = ky + .004 * h                  # over both the key up and the key down
            area = (kx - rx * 1.1, cy - rx * 1.15, kx + rx * 1.1, cy + rx * 1.15)
            shape = lambda d, b: d.ellipse(b, fill=255)
        box = (max(0, int(area[0])), max(0, int(area[1])), min(w, int(area[2]) + 1), min(h, int(area[3]) + 1))
        mask = Image.new("L", (box[2] - box[0], box[3] - box[1]))
        shape(ImageDraw.Draw(mask), (1, 1, mask.width - 2, mask.height - 2))
        patch = pressed.crop(box)
        patch.putalpha(mask.filter(ImageFilter.GaussianBlur(0.8)))
        patch.save(keep(CLASSIC / "open/down" / f"{n}.png"), optimize=True)
        rects.append((name, box[0] / w, box[1] / h, (box[2] - box[0]) / w, (box[3] - box[1]) / h))
    return rects

def num(v):
    return f"{v:.5g}f" if "." in f"{v:.5g}" or "e" in f"{v:.5g}" else f"{v:.5g}.f"

def point(p):
    return "{ " + f"{num(p[0])}, {num(p[1])}" + " }"

def rows(name, kind, items):
    return f"inline constexpr {kind} {name}[] = {{\n" + "".join(f"    {i},\n" for i in items) + "};\n"

def header(opened, closed, rects):
    char = lambda c: "' '" if c == " " else "'\\''" if c == "'" else f"'{c}'"
    # shift keys have no character: they get codes of their own
    codes = {"SHIFT": "KEY_SHIFT", "SHIFTR": "KEY_SHIFT_RIGHT", "CAPSLOCK": "KEY_CAPS"}
    code = lambda c: codes.get(c) or "L" + char(c)
    text = "// Made by tools/typewriter/pack.py from the renders. Do not edit: run it again.\n"
    text += "// Positions are fractions of a picture, from its top left.\n#pragma once\n\nnamespace tw {\n\n"
    text += "struct Spot { float x, y; };\nstruct Area { float x, y, w, h; };\nstruct KeyPicture { wchar_t key; Area at; };\n"
    text += "constexpr wchar_t KEY_SHIFT = 1, KEY_SHIFT_RIGHT = 2, KEY_CAPS = 3;\n\n"
    bars = len(opened["bars"])
    text += f"constexpr int BARS = {bars}, BAR_STEPS = {len(opened['fan'][0]) - 1}, CLOSE_FRAMES = {len(closed['sprites'][0])};\n"
    for prefix, data in (("OPEN", opened), ("CLOSE", closed)):
        text += f"constexpr float {prefix}_W = {num(data['size'][0])}, {prefix}_H = {num(data['size'][1])}, "
        text += f"{prefix}_PRINT = {num(data['print'][1])}, {prefix}_SHEET_END = {num(data['sheetEnd'])};\n"
        text += f"inline constexpr wchar_t {prefix}_BARS[] = L\"{''.join(data['bars'])}\";\n"
    text += f"constexpr float OPEN_PLATEN_TOP = {num(opened['platenTop'][1])};\n"
    text += rows("SPOOL", "Spot", [point(p) for p in opened["ribbon"]["spool"]])
    text += rows("RIBBON_GUIDE", "Spot", [point(p) for p in opened["ribbon"]["guide"]])
    text += "// each bar: its pivot, then where its head is at every step of the swing\n"
    text += f"inline constexpr Spot FAN[BARS][BAR_STEPS + 1] = {{\n" + "".join(
        "    { " + ", ".join(point(p) for p in bar) + " },\n" for bar in opened["fan"]) + "};\n"
    text += f"inline constexpr Area CLOSE_SPRITES[BARS][CLOSE_FRAMES] = {{\n" + "".join(
        "    { " + ", ".join("{ " + ", ".join(map(num, r)) + " }" for r in frames) + " },\n" for frames in closed["sprites"]) + "};\n"
    text += rows("PRESSED", "KeyPicture", ["{ " + code(name) + ", { " + ", ".join(map(num, area)) + " } }" for name, *area in rects])
    text += "\n}\n"
    HEADER.write_text(text, encoding="utf-8", newline="\n")

def main():
    opened, closed = layout("open"), layout("close")
    for name in ("machine", "clips", "guide", "keys"):
        picture(OUT / "open" / f"{name}.png", CLASSIC / "open" / f"{name}.png")
    picture(OUT / "open/carriage.png", CLASSIC / "open/carriage.png", brighten=1.15)
    shutil.copy(OUT / "open/desk.jpg", keep(CLASSIC / "open/desk.jpg"))
    for name in ("carriage", "clips", "guide", "machine"):
        picture(OUT / "close" / f"{name}.png", CLASSIC / "close" / f"{name}.png", quantize=False)   # banding shows this close
    shutil.copy(OUT / "close/back.jpg", keep(CLASSIC / "close/back.jpg"))
    for bar in range(len(closed["sprites"])):
        for frame in range(len(closed["sprites"][bar])):
            picture(OUT / "close/bar" / f"{bar}-{frame}.png", CLASSIC / "close/bar" / f"{bar}-{frame}.png")
    picture(OUT / "open/typebar.png", CLASSIC / "typebar.png", brighten=1.25, quantize=False)
    paper()
    for wav in (OUT / "sound").glob("*.wav"):
        shutil.copy(wav, keep(RES / "sound" / wav.name))
    header(opened, closed, pressed_keys(opened["keys"]))
    for folder in (RES, CLASSIC):
        print(f"{sum(f.stat().st_size for f in folder.rglob('*') if f.is_file()) / 1e6:.1f} MB in {folder}")

main()
