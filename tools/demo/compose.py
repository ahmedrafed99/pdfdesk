"""Edits the filmed take into the demo video: title cards, window frame, camera, cursor, captions and sound."""
import bisect
import json
import subprocess
from functools import lru_cache
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont
import soundtrack
from common import FONTS, FPS, FRAMES, ROOT, TIMELINE, VIDEO, WORK

W, H = 1920, 1080
TITLE_BAR = 36
INTRO, OUTRO, FADE = 2.0, 3.0, 0.5
INK, SOFT, ACCENT = (244, 236, 220), (170, 158, 138), (201, 120, 90)
CREDIT = ("Typewriter sounds: “WWS Typewriter” by Work With Sounds / Konrad Gutkowski, CC BY 4.0, "
          "cut into single strikes.")


@lru_cache
def font(size, weight=400):
    name = "Literata-SemiBold.ttf" if weight >= 500 else "Literata-Regular.ttf"
    return ImageFont.truetype(str(FONTS / name), size)


def ease(k):
    k = min(1.0, max(0.0, k))
    return k * k * (3 - 2 * k)


def backdrop():
    """A warm dark desk with a soft pool of light."""
    glow = Image.new("L", (W // 8, H // 8), 0)
    ImageDraw.Draw(glow).ellipse((20, -40, W // 8 - 20, H // 8 - 20), fill=255)
    glow = glow.filter(ImageFilter.GaussianBlur(30)).resize((W, H), Image.BICUBIC)
    return Image.composite(Image.new("RGB", (W, H), (58, 46, 34)), Image.new("RGB", (W, H), (14, 12, 10)), glow)


class Take:
    def __init__(self):
        data = json.loads(TIMELINE.read_text())
        self.size = tuple(data["size"])
        self.frames, self.scenes = data["frames"], data["scenes"]
        self.cursor, self.sounds = data["cursor"], data["sounds"]
        self.times = [t for t, _ in self.frames]
        self.cursor_times = [c[0] for c in self.cursor]
        self.begin, self.end = self.scenes[0][0], self.scenes[-1][1]
        # presses of the mouse button
        self.clicks = [c[0] for p, c in zip(self.cursor, self.cursor[1:]) if c[3] and not p[3]]
        self.window = (self.size[0], self.size[1] + TITLE_BAR)
        self.at = ((W - self.window[0]) // 2, 46)
        self.moves = self._camera(data["camera"])

    def _camera(self, asked):
        """(start, seconds, from, to), each end a (x, y, zoom) of the stage point shown at the screen's centre."""
        state, moves = (W / 2, H / 2, 1.0), []
        for start, seconds, x, y, zoom in asked:
            if zoom <= 1:
                goal = (W / 2, H / 2, 1.0)
            else:
                half_w, half_h = W / 2 / zoom, H / 2 / zoom
                goal = (min(W - half_w, max(half_w, self.at[0] + x)),
                        min(H - half_h, max(half_h, self.at[1] + TITLE_BAR + y)), zoom)
            moves.append((start, max(seconds, 0.001), state, goal))
            state = goal
        return moves

    def camera(self, t):
        state = (W / 2, H / 2, 1.0)
        for start, seconds, a, b in self.moves:
            if t >= start:
                k = ease((t - start) / seconds)
                state = tuple(p + (q - p) * k for p, q in zip(a, b))
        return state

    @lru_cache(maxsize=4)
    def window_image(self, index):
        shot = Image.open(FRAMES / f"{index:05d}.jpg").convert("RGB")
        bar = shot.getpixel((shot.width // 2, 2))
        ink = (40, 34, 26) if sum(bar) > 380 else (215, 208, 195)
        window = Image.new("RGB", self.window, bar)
        window.paste(shot, (0, TITLE_BAR))
        d = ImageDraw.Draw(window)
        window.paste(icon(20), (14, 8), icon(20))
        d.text((44, TITLE_BAR / 2), "PDF Desk", font=font(15), fill=ink, anchor="lm")
        x, y = self.size[0] - 28, TITLE_BAR / 2
        d.line((x - 5, y - 5, x + 5, y + 5), fill=ink)
        d.line((x - 5, y + 5, x + 5, y - 5), fill=ink)
        d.rectangle((x - 51, y - 5, x - 41, y + 5), outline=ink)
        d.line((x - 97, y, x - 87, y), fill=ink)
        return window

    def shot(self, t):
        i = max(0, bisect.bisect_right(self.times, t) - 1)
        return self.window_image(self.frames[i][1])

    def pointer(self, t):
        """Cursor position in the window and the time of the last press, or None before it first moves."""
        i = bisect.bisect_right(self.cursor_times, t) - 1
        if i < 0:
            return None
        return self.cursor[i][1], self.cursor[i][2] + TITLE_BAR


@lru_cache
def icon(size):
    img = Image.open(ROOT / "native" / "res" / "icon.ico")
    img.size = max(img.ico.sizes())
    return img.convert("RGBA").resize((size, size), Image.LANCZOS)


@lru_cache
def arrow():
    """A pointer, drawn large and scaled down so its edges stay smooth."""
    shape = [(4, 4), (4, 108), (30, 84), (48, 126), (68, 117), (50, 76), (86, 76)]
    img = Image.new("RGBA", (96, 136), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.polygon(shape, fill=(255, 255, 255, 255))
    d.line(shape + shape[:1], fill=(20, 18, 15, 255), width=7, joint="curve")
    return img


@lru_cache
def shadow(size):
    img = Image.new("L", (size[0] + 160, size[1] + 160), 0)
    ImageDraw.Draw(img).rounded_rectangle((80, 100, 80 + size[0], 100 + size[1]), 16, fill=190)
    return img.filter(ImageFilter.GaussianBlur(28))


@lru_cache
def corners(size):
    mask = Image.new("L", size, 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, size[0] - 1, size[1] - 1), 12, fill=255)
    return mask


def stage(take, t, back):
    cx, cy, zoom = take.camera(t)

    def to_screen(x, y):
        return (x - cx) * zoom + W / 2, (y - cy) * zoom + H / 2

    out = back.copy()
    left, top = to_screen(*take.at)
    ww, wh = take.window
    soft = shadow(take.window)
    soft = soft.resize((round(soft.width * zoom), round(soft.height * zoom)), Image.BILINEAR)
    out.paste((0, 0, 0), (round(left - 80 * zoom), round(top - 80 * zoom)), soft)
    # only the part of the window that is on screen is resampled
    x0, y0 = max(0, round(left)), max(0, round(top))
    x1, y1 = min(W, round(left + ww * zoom)), min(H, round(top + wh * zoom))
    source = ((x0 - left) / zoom, (y0 - top) / zoom, (x1 - left) / zoom, (y1 - top) / zoom)
    source = (max(0, source[0]), max(0, source[1]), min(ww, source[2]), min(wh, source[3]))
    window = take.shot(t)
    part = window if zoom == 1 else window.resize((x1 - x0, y1 - y0), Image.LANCZOS, box=source)
    mask = corners(take.window)
    if zoom != 1:
        mask = mask.resize((x1 - x0, y1 - y0), Image.BILINEAR, box=source)
    out.paste(part, (x0, y0), mask)
    pointer(out, take, t, to_screen, zoom)
    return out


def pointer(out, take, t, to_screen, zoom):
    at = take.pointer(t)
    typing = any(-0.2 < t - s < 0.9 for s, _ in take.sounds)     # out of the way of the typewriter
    if not at or typing:
        return
    x, y = to_screen(take.at[0] + at[0], take.at[1] + at[1])
    for press in take.clicks:
        age = t - press
        if 0 <= age < 0.45:
            r = (10 + 60 * ease(age / 0.45)) * zoom / 2
            ring = Image.new("RGBA", out.size, (0, 0, 0, 0))
            ImageDraw.Draw(ring).ellipse((x - r, y - r, x + r, y + r), outline=ACCENT + (int(230 * (1 - age / 0.45)),), width=4)
            out.paste(ring, (0, 0), ring)
    size = (round(24 * zoom), round(34 * zoom))
    img = arrow().resize(size, Image.LANCZOS)
    out.paste(img, (round(x - zoom), round(y - zoom)), img)


def caption(out, take, t):
    for start, end, text in take.scenes:
        if start <= t < end:
            alpha = ease((t - start - 0.15) / 0.4) * ease((end - t) / 0.3)
            f = font(30, 500)
            width = f.getlength(text) + 64
            layer = Image.new("RGBA", (W, 90), (0, 0, 0, 0))
            d = ImageDraw.Draw(layer)
            lift = 8 * (1 - ease((t - start - 0.15) / 0.5))
            d.rounded_rectangle((W / 2 - width / 2, 14 + lift, W / 2 + width / 2, 76 + lift), 31, fill=(22, 18, 14, 232),
                                outline=(120, 100, 76, 150))
            d.text((W / 2, 45 + lift), text, font=f, fill=INK + (255,), anchor="mm")
            layer.putalpha(layer.getchannel("A").point(lambda a: int(a * alpha)))
            out.paste(layer, (0, H - 100), layer)


def card(back, t, lines):
    """A title card; each line is (text, size, weight, colour, y) and rises in after the one before."""
    out = back.convert("RGBA")
    logo = icon(150).copy()
    logo.putalpha(logo.getchannel("A").point(lambda a: int(a * ease(t / 0.6))))
    out.alpha_composite(logo, (W // 2 - 75, 250 + round(20 * (1 - ease(t / 0.8)))))
    for n, (text, size, weight, colour, y) in enumerate(lines):
        k = ease((t - 0.25 - n * 0.22) / 0.7)
        layer = Image.new("RGBA", (W, size * 3), (0, 0, 0, 0))
        ImageDraw.Draw(layer).text((W / 2, size * 1.5), text, font=font(size, weight), fill=colour + (int(255 * k),), anchor="mm")
        out.alpha_composite(layer, (0, round(y - size * 1.5 + 18 * (1 - k))))
    return out.convert("RGB")


def compose():
    take, back = Take(), backdrop()
    body = take.end - take.begin
    total = INTRO + body + OUTRO
    opening = [("PDF Desk", 104, 600, INK, 500), ("Read. Mark up. Sign. Merge. Write.", 36, 400, SOFT, 620)]
    closing = [("PDF Desk", 88, 600, INK, 490), ("A quiet PDF app for Windows.", 38, 400, INK, 600),
               ("Your files stay on your computer.", 30, 400, SOFT, 660), (CREDIT, 18, 400, SOFT, 1020)]

    def offset(s):
        return s - take.begin + INTRO

    audio = WORK / "soundtrack.wav"
    soundtrack.write(audio, total, [(offset(s), kind) for s, kind in take.sounds],
                     [offset(s) for s in take.clicks if take.begin <= s <= take.end])

    ffmpeg = subprocess.Popen(
        ["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", str(FPS),
         "-i", "-", "-i", str(audio), "-c:v", "libx264", "-preset", "slow", "-crf", "18", "-pix_fmt", "yuv420p",
         "-c:a", "aac", "-b:a", "192k", "-movflags", "+faststart", str(VIDEO)], stdin=subprocess.PIPE)
    black = Image.new("RGB", (W, H))
    for n in range(int(total * FPS)):
        t = n / FPS
        if t < INTRO + FADE and t < INTRO:
            frame = card(back, t, opening)
            if t > INTRO - FADE:
                first = stage(take, take.begin, back)
                frame = Image.blend(frame, first, ease((t - INTRO + FADE) / FADE))
        elif t < INTRO + body:
            s = take.begin + t - INTRO
            frame = stage(take, s, back)
            caption(frame, take, s)
        else:
            u = t - INTRO - body
            frame = card(back, u, closing)
            if u < FADE:
                frame = Image.blend(stage(take, take.end, back), frame, ease(u / FADE))
        fade = min(ease(t / 0.4), ease((total - t) / 0.8))
        if fade < 1:
            frame = Image.blend(black, frame, fade)
        ffmpeg.stdin.write(frame.tobytes())
    ffmpeg.stdin.close()
    if ffmpeg.wait():
        raise RuntimeError("ffmpeg could not write the video")
    print(f"{VIDEO} ({total:.1f} s, {VIDEO.stat().st_size / 1e6:.1f} MB)")


if __name__ == "__main__":
    compose()
