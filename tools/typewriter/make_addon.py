"""Packs the classic typewriter's pictures into the one file the app downloads, and writes the header
that tells the app its address, size and fingerprint. Run from the repo root:
    python tools/typewriter/make_addon.py
The pack (native/build/classic.typewriter) is the file to attach to the GitHub release named TAG.
Change VERSION whenever the pictures change, so apps built earlier keep finding the ones they know."""
import hashlib, struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "native/res/typewriter-classic"
PACK = ROOT / "native/build/classic.typewriter"
HEADER = ROOT / "native/src/typewriter_addon.h"
VERSION = 1
TAG = f"typewriter-classic-v{VERSION}"
URL = f"https://github.com/ahmedrafed99/pdfdesk/releases/download/{TAG}/{PACK.name}"


def pack():
    """ "TWPK", the number of files, then each one's name (UTF-16) and contents, each after its length."""
    files = sorted(f for f in SOURCE.rglob("*") if f.is_file())
    out = bytearray(b"TWPK" + struct.pack("<I", len(files)))
    for f in files:
        name = f.relative_to(SOURCE).as_posix().replace("/", "\\")
        data = f.read_bytes()
        out += struct.pack("<I", len(name)) + name.encode("utf-16-le")
        out += struct.pack("<Q", len(data)) + data
    return bytes(out)


def main():
    data = pack()
    PACK.parent.mkdir(parents=True, exist_ok=True)
    PACK.write_bytes(data)
    HEADER.write_text(
        "// Made by tools/typewriter/make_addon.py. Do not edit: run it again.\n"
        "#pragma once\n#include <cstddef>\n\nnamespace tw {\n\n"
        f'inline constexpr wchar_t ADDON_URL[] = L"{URL}";\n'
        f'inline constexpr wchar_t ADDON_FOLDER[] = L"{TAG}";        // in the data folder\n'
        f"inline constexpr size_t ADDON_SIZE = {len(data)};\n"
        f'inline constexpr char ADDON_SHA256[] = "{hashlib.sha256(data).hexdigest()}";\n\n}}\n',
        encoding="utf-8", newline="\n")
    print(f"{len(data) / 1e6:.1f} MB in {PACK}")


main()
