"""The demo's sound: the app's own typewriter recordings at the moments of typing, and a soft tick for clicks."""
import wave
import numpy as np
from common import SOUNDS

RATE = 48000


def load(name):
    with wave.open(str(SOUNDS / f"{name}.wav")) as f:
        data = np.frombuffer(f.readframes(f.getnframes()), np.int16).astype(np.float32) / 32768
        data = data.reshape(-1, f.getnchannels()).mean(axis=1)
        rate = f.getframerate()
    return np.interp(np.arange(0, len(data), rate / RATE), np.arange(len(data)), data)


def tick():
    t = np.arange(int(RATE * 0.02)) / RATE
    noise = np.random.default_rng(3).standard_normal(len(t))
    return (0.6 * np.sin(2 * np.pi * 1900 * t) + 0.25 * noise) * np.exp(-t * 420) * 0.16


def write(path, length, keys, clicks):
    """keys: (seconds, "key" or "return"); clicks: seconds."""
    strikes = [load(f"key{i}") for i in range(8)]
    ret, click = load("return"), tick()
    out = np.zeros(int(length * RATE))

    def add(at, clip):
        start = int(at * RATE)
        if 0 <= start < len(out):
            part = clip[: len(out) - start]
            out[start:start + len(part)] += part

    for i, (at, kind) in enumerate(keys):
        add(at, ret if kind == "return" else strikes[i * 5 % 8])
    for at in clicks:
        add(at, click)
    out *= min(1.0, 0.9 / max(1e-6, np.abs(out).max()))
    with wave.open(str(path), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(RATE)
        f.writeframes((out * 32767).astype(np.int16).tobytes())
