# Cuts Literata down to what the app uses (regular and semibold, Latin only, the design for small text) and
# writes the two files built into the exe, native/res/fonts/Literata-*.ttf. Only needed when the font or this
# selection changes. Needs fontTools. Run from the repo root:
#   powershell -ExecutionPolicy Bypass -File tools/fetch-fonts.ps1
#   python tools/make-font.py
import os
import shutil

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

SOURCE, DEST = "native/third_party/fonts", "native/res/fonts"
# Latin with its accented letters, punctuation, currency signs, and the few symbols of the interface.
# Anything else is drawn with a Windows font.
CHARACTERS = "U+0020-007E,U+00A0-024F,U+02B0-036F,U+1E00-1EFF,U+2000-206F,U+20A0-20C0,U+2122,U+2190-2193,U+2212"
OPTICAL_SIZE = 12

os.makedirs(DEST, exist_ok=True)
for style, weight in (("Regular", 400), ("SemiBold", 600)):
    font = TTFont(f"{SOURCE}/Literata.ttf")
    font = instantiateVariableFont(font, {"wght": weight, "opsz": OPTICAL_SIZE})

    options = subset.Options()
    options.layout_features = ["kern", "mark", "mkmk", "ccmp", "liga", "locl", "tnum", "lnum"]
    options.name_IDs = [0, 13, 14]          # copyright and licence; the names are written below
    cutter = subset.Subsetter(options)
    cutter.populate(unicodes=subset.parse_unicodes(CHARACTERS))
    cutter.subset(font)
    del font["STAT"]                        # describes the other designs; Windows would add "12pt" to the name

    # one family, "Literata", with two weights, both for DirectWrite and for GDI
    names = {1: "Literata" if weight == 400 else f"Literata {style}", 2: "Regular",
             4: f"Literata {style}", 6: f"Literata-{style}", 16: "Literata", 17: style}
    for name_id, value in names.items():
        font["name"].setName(value, name_id, 3, 1, 0x409)
    font["OS/2"].usWeightClass = weight
    font.save(f"{DEST}/Literata-{style}.ttf")
    print(style, os.path.getsize(f"{DEST}/Literata-{style}.ttf"), "bytes")

shutil.copyfile(f"{SOURCE}/Literata-OFL.txt", f"{DEST}/Literata-OFL.txt")
