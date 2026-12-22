"""Downloads the recordings and cuts them into native/build/typewriter-work/out/sound/*.wav. Needs ffmpeg and numpy.
Run from the repo root:  python tools/typewriter/cut_sounds.py"""
import shutil, subprocess, urllib.request
from pathlib import Path
import numpy as np
import wave

WORK = Path(__file__).resolve().parents[2] / "native/build/typewriter-work"
SRC, OUT = WORK / "sound-src", WORK / "out" / "sound"
FILES = {
    "typing.ogg": "https://upload.wikimedia.org/wikipedia/commons/2/25/WWS_Typewriter.ogg",   # CC BY 4.0
    "bell.wav": "https://upload.wikimedia.org/wikipedia/commons/9/9f/406243_stubb_typewriter-ding-near-mono.wav",   # CC0
}
RATE = 44100

def load(name):
    path = SRC / name
    if not path.exists():
        req = urllib.request.Request(FILES[name], headers={"User-Agent": "sound-fetch/1.0"})
        with urllib.request.urlopen(req, timeout=120) as r, open(path, "wb") as f:
            shutil.copyfileobj(r, f)
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(path), "-f", "f32le", "-ac", "1", "-ar", str(RATE), "-"],
                         check=True, capture_output=True).stdout
    return np.frombuffer(raw, np.float32).copy()

def save(name, clip, peak=0.85):
    clip = clip * (peak / np.abs(clip).max())
    fade = int(RATE * 0.02)
    clip[-fade:] *= np.linspace(1, 0, fade)
    with wave.open(str(OUT / f"{name}.wav"), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes((clip * 32767).astype(np.int16).tobytes())

SRC.mkdir(parents=True, exist_ok=True)
OUT.mkdir(parents=True, exist_ok=True)
audio = load("typing.ogg")
hop = RATE // 200   # 5 ms
level = np.array([np.sqrt(np.mean(audio[i:i + hop] ** 2)) for i in range(0, len(audio) - hop, hop)])
loud = np.percentile(level, 99)
onsets = []
for i in range(4, len(level)):   # a sharp rise out of a quieter moment
    if level[i] > loud * 0.25 and level[i] > 3 * level[i - 4:i - 1].mean() and (not onsets or i - onsets[-1] > 16):
        onsets.append(i)
gaps = [(b - a) * 0.005 for a, b in zip(onsets, onsets[1:] + [len(level)])]
strikes = [(level[i:i + 8].max(), i, g) for i, g in zip(onsets, gaps) if g >= 0.11]
middle = np.median([s[0] for s in strikes])
best = sorted(strikes, key=lambda s: abs(s[0] - middle))[:8]   # typical strikes, not the odd ones
for n, (_, i, gap) in enumerate(best):
    save(f"key{n}", audio[i * hop - hop: i * hop + int(min(gap - 0.01, 0.22) * RATE)])
print("onsets", len(onsets), "isolated", len(strikes), "kept", len(best))

# the carriage return: the longest stretch that stays noisy
busy = np.convolve(level, np.ones(20) / 20, "same") > loud * 0.12
runs, start = [], None
for i, b in enumerate([*busy, False]):
    if b and start is None:
        start = i
    elif not b and start is not None:
        runs.append((i - start, start))
        start = None
length, start = max(runs)
print("longest run", start * 0.005, "s for", length * 0.005, "s; others", sorted((n * 0.005 for n, _ in runs), reverse=True)[:5])
save("return", audio[start * hop: (start + min(length, 180)) * hop], 0.7)
save("bell", load("bell.wav"), 0.6)
