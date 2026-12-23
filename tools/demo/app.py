"""Starts PDF Desk on the demo's data folder and drives it with window messages, so the real mouse is left alone.

Positions are in DIPs of the client area; negative x or y count from the right or bottom edge.
"""
import ctypes
import math
import os
import subprocess
import time
from ctypes import wintypes as wt
from common import CLIENT, DATA, EXE

user32 = ctypes.WinDLL("user32")
kernel32 = ctypes.WinDLL("kernel32")
user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
user32.PostMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
kernel32.GlobalAlloc.restype = kernel32.GlobalLock.restype = ctypes.c_void_p
kernel32.GlobalAlloc.argtypes = [wt.UINT, ctypes.c_size_t]
kernel32.GlobalLock.argtypes = kernel32.GlobalUnlock.argtypes = [ctypes.c_void_p]

WM_CLOSE, WM_KEYDOWN, WM_KEYUP, WM_CHAR = 0x10, 0x100, 0x101, 0x102
WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_MOUSEWHEEL, WM_DROPFILES = 0x200, 0x201, 0x202, 0x20A, 0x233


def windows_of(pid):
    found = []

    def visit(hwnd, _):
        owner = wt.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(hwnd):
            found.append(hwnd)
        return True

    user32.EnumWindows(ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)(visit), 0)
    return found


def pack(x, y):
    return (int(y) & 0xFFFF) << 16 | (int(x) & 0xFFFF)


class App:
    def __init__(self, *files):
        env = dict(os.environ, PDFDESK_DATA=str(DATA))
        self.process = subprocess.Popen([str(EXE), *map(str, files)], env=env)
        for _ in range(100):
            time.sleep(0.1)
            if windows_of(self.process.pid):
                break
        else:
            raise RuntimeError("PDF Desk did not open a window")
        time.sleep(1.5)
        self.hwnd = windows_of(self.process.pid)[0]
        self.scale = user32.GetDpiForWindow(self.hwnd) / 96
        outer, client = wt.RECT(), wt.RECT()
        user32.GetWindowRect(self.hwnd, ctypes.byref(outer))
        user32.GetClientRect(self.hwnd, ctypes.byref(client))
        width = CLIENT[0] + outer.right - outer.left - client.right
        height = CLIENT[1] + outer.bottom - outer.top - client.bottom
        user32.SetWindowPos(self.hwnd, None, 40, 20, width, height, 0x0004 | 0x0010)    # keep z-order, do not activate
        time.sleep(0.8)
        origin = wt.POINT(0, 0)
        user32.GetClientRect(self.hwnd, ctypes.byref(client))
        user32.ClientToScreen(self.hwnd, ctypes.byref(origin))
        self.size = (client.right, client.bottom)
        self.w, self.h = client.right / self.scale, client.bottom / self.scale
        self.origin = (origin.x, origin.y)
        self.at = (self.w / 2, self.h / 2)
        self.log = None             # a Timeline while filming

    def point(self, x, y):
        return (x + self.w if x < 0 else x), (y + self.h if y < 0 else y)

    def frame_pixel(self, x, y):
        """Where a DIP position is in the filmed picture, which is the client area."""
        x, y = self.point(x, y)
        return x * self.scale, y * self.scale

    def post(self, message, w=0, l=0):
        user32.PostMessageW(self.hwnd, message, w, l)

    def _mouse(self, message, buttons=0):
        x, y = self.at
        self.post(message, buttons, pack(x * self.scale, y * self.scale))
        if self.log:
            self.log.cursor(*self.frame_pixel(*self.at), down=bool(buttons))

    def glide(self, x, y, seconds=0.7, held=False):
        (x0, y0), (x1, y1) = self.at, self.point(x, y)
        steps = max(1, int(seconds * 60))
        start = time.perf_counter()
        for i in range(1, steps + 1):
            k = (1 - math.cos(math.pi * i / steps)) / 2
            self.at = (x0 + (x1 - x0) * k, y0 + (y1 - y0) * k)
            self._mouse(WM_MOUSEMOVE, 1 if held else 0)
            time.sleep(max(0, start + seconds * i / steps - time.perf_counter()))

    def click(self, x, y, seconds=0.7, after=0.7):
        self.glide(x, y, seconds)
        self._mouse(WM_LBUTTONDOWN, 1)
        time.sleep(0.09)
        self._mouse(WM_LBUTTONUP)
        time.sleep(after)

    def drag(self, *points, seconds=0.9, after=0.6):
        self.glide(*points[0])
        self._mouse(WM_LBUTTONDOWN, 1)
        for p in points[1:]:
            self.glide(*p, seconds=seconds / (len(points) - 1), held=True)
        self._mouse(WM_LBUTTONUP)
        time.sleep(after)

    def wheel(self, notches, seconds=1.0, after=0.6):
        """Scrolls smoothly; positive goes down the page."""
        steps = max(1, int(seconds * 30))
        x, y = self.at
        screen = pack(self.origin[0] + x * self.scale, self.origin[1] + y * self.scale)
        done = 0
        for i in range(1, steps + 1):
            target = round(-notches * 120 * (1 - math.cos(math.pi * i / steps)) / 2)
            self.post(WM_MOUSEWHEEL, ((target - done) & 0xFFFF) << 16, screen)
            done = target
            time.sleep(seconds / steps)
        time.sleep(after)

    def type(self, text, pace=0.09, sound=False, after=0.6):
        for i, c in enumerate(text):
            self.post(WM_CHAR, ord("\r" if c == "\n" else c), 0)
            if sound and self.log:
                self.log.sound("return" if c == "\n" else "key")
            # an uneven rhythm, the same on every run
            time.sleep(pace * (0.7 + (i * 7919 % 100) / 140) + (0.45 if c == "\n" else 0))
        self.post(WM_KEYUP, 65, 0xC0000001)
        time.sleep(after)

    def key(self, vk, after=0.6):
        self.post(WM_KEYDOWN, vk, 1)
        self.post(WM_KEYUP, vk, 0xC0000001)
        time.sleep(after)

    def drop(self, files, after=1.5):
        """Drops files on the window, as dragging them from Explorer would."""
        names = ("\0".join(map(str, files)) + "\0\0").encode("utf-16-le")
        header = (20).to_bytes(4, "little") + bytes(12) + (1).to_bytes(4, "little")     # DROPFILES, wide names
        block = kernel32.GlobalAlloc(0x0042, len(header) + len(names))
        ctypes.memmove(kernel32.GlobalLock(block), header + names, len(header) + len(names))
        kernel32.GlobalUnlock(block)
        self.post(WM_DROPFILES, block, 0)
        time.sleep(after)

    def close(self):
        for hwnd in windows_of(self.process.pid):
            user32.PostMessageW(hwnd, WM_CLOSE, 0, 0)
        try:
            self.process.wait(4)
        except subprocess.TimeoutExpired:
            self.process.kill()     # our own instance, asking about unsaved edits
