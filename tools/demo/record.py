"""Films one window by copying its picture at a steady rate, and notes on the same clock what was done to it.

The window itself is asked for its picture, so it may be covered by others, and each frame is current.
"""
import ctypes
import io
import json
import queue
import threading
import time
from ctypes import wintypes as wt
from PIL import Image
from common import FPS, FRAMES, TIMELINE

user32 = ctypes.WinDLL("user32")
gdi32 = ctypes.WinDLL("gdi32")
user32.GetDC.restype = gdi32.CreateCompatibleDC.restype = gdi32.CreateDIBSection.restype = ctypes.c_void_p
gdi32.SelectObject.restype = ctypes.c_void_p
user32.GetDC.argtypes = [wt.HWND]
gdi32.CreateCompatibleDC.argtypes = [ctypes.c_void_p]
gdi32.SelectObject.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
gdi32.CreateDIBSection.argtypes = [ctypes.c_void_p, ctypes.c_void_p, wt.UINT, ctypes.c_void_p, ctypes.c_void_p, wt.DWORD]
user32.PrintWindow.argtypes = [wt.HWND, ctypes.c_void_p, wt.UINT]

PW_CLIENT_AS_SHOWN = 0x1 | 0x2      # the client area only, with what the graphics card drew


class Header(ctypes.Structure):
    _fields_ = [("size", wt.DWORD), ("width", wt.LONG), ("height", wt.LONG), ("planes", wt.WORD), ("bits", wt.WORD),
                ("compression", wt.DWORD), ("image", wt.DWORD), ("xppm", wt.LONG), ("yppm", wt.LONG),
                ("used", wt.DWORD), ("important", wt.DWORD)]


class Grabber:
    def __init__(self, hwnd, size):
        self.hwnd = hwnd
        header = Header(ctypes.sizeof(Header), size[0], -size[1], 1, 32)     # negative height: top row first
        self.dc = gdi32.CreateCompatibleDC(None)
        self.pixels = ctypes.c_void_p()
        bitmap = gdi32.CreateDIBSection(self.dc, ctypes.byref(header), 0, ctypes.byref(self.pixels), None, 0)
        gdi32.SelectObject(self.dc, bitmap)
        self.length = size[0] * size[1] * 4

    def grab(self):
        user32.PrintWindow(self.hwnd, self.dc, PW_CLIENT_AS_SHOWN)
        return ctypes.string_at(self.pixels, self.length)


class Timeline:
    """Frames, cursor moves, sounds, camera moves and scenes of one take."""

    def __init__(self):
        self.start = time.perf_counter()
        self.held_until = 0.0
        self.data = {"frames": [], "cursor": [], "sounds": [], "camera": [], "scenes": []}

    def now(self):
        return time.perf_counter() - self.start

    def hold(self, seconds):
        """Stops grabbing for a moment. Every grab makes the window repaint, which restarts delays that wait
        for it to be still, such as the one before the merge preview is built."""
        self.held_until = self.now() + seconds
        time.sleep(seconds)

    def cursor(self, x, y, down):
        self.data["cursor"].append((self.now(), x, y, down))

    def sound(self, kind):
        self.data["sounds"].append((self.now(), kind))

    def camera(self, x, y, zoom, seconds):
        self.data["camera"].append((self.now(), seconds, x, y, zoom))

    def scene(self, caption):
        self.end_scene()
        self.data["scenes"].append([self.now(), None, caption])

    def end_scene(self):
        if self.data["scenes"] and self.data["scenes"][-1][1] is None:
            self.data["scenes"][-1][1] = self.now()


class Recorder:
    def __init__(self, hwnd, size):
        self.size = size
        FRAMES.mkdir(parents=True, exist_ok=True)
        self.grabber = Grabber(hwnd, size)
        self.timeline = Timeline()
        self.pending = queue.Queue()
        self.running = True
        self.threads = [threading.Thread(target=self._film)] + [threading.Thread(target=self._save) for _ in range(4)]
        for t in self.threads:
            t.start()

    def _film(self):
        last, count, due = None, 0, time.perf_counter()
        while self.running:
            at = self.timeline.now()
            raw = last if at < self.timeline.held_until else self.grabber.grab()
            if raw != last:
                last = raw
                self.timeline.data["frames"].append((at, count))
                self.pending.put((count, raw))
                count += 1
            due = max(due + 1 / FPS, time.perf_counter())
            time.sleep(max(0, due - time.perf_counter()))
        for _ in range(4):
            self.pending.put(None)

    def _save(self):
        while (item := self.pending.get()) is not None:
            index, raw = item
            out = io.BytesIO()
            Image.frombuffer("RGB", self.size, raw, "raw", "BGRX").save(out, "JPEG", quality=95, subsampling=0)
            (FRAMES / f"{index:05d}.jpg").write_bytes(out.getvalue())

    def stop(self):
        self.timeline.end_scene()
        self.running = False
        for t in self.threads:
            t.join()
        TIMELINE.write_text(json.dumps(dict(self.timeline.data, size=self.size)))
        print(f"filmed {self.timeline.now():.1f} s, {len(self.timeline.data['frames'])} different frames")
