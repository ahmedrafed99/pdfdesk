"""Downloads the CC0 materials and room light the renders use into native/build/typewriter-work/assets/.
Run from the repo root:  python tools/typewriter/fetch_assets.py"""
import shutil, urllib.request, zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2] / "native/build/typewriter-work/assets"
AMBIENT = ["Metal009", "Paper001", "Wood049"]
HDRI = "https://dl.polyhaven.org/file/ph-assets/HDRIs/hdr/2k/brown_photostudio_02_2k.hdr"

def fetch(url, path):
    if not path.exists():
        with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "asset-fetch"}), timeout=300) as r, open(path, "wb") as f:
            shutil.copyfileobj(r, f)
    print(path.name, path.stat().st_size)

ROOT.mkdir(parents=True, exist_ok=True)
fetch(HDRI, ROOT / "room.hdr")
for name in AMBIENT:
    z = ROOT / f"{name}.zip"
    fetch(f"https://ambientcg.com/get?file={name}_2K-JPG.zip", z)
    with zipfile.ZipFile(z) as arc:
        for member in arc.namelist():
            if member.endswith(".jpg") and "/" not in member and "\\" not in member:
                arc.extract(member, ROOT)
print(sorted(p.name for p in ROOT.glob("*.jpg")))
