"""What happens on screen: the app is prepared off camera, then each scene is played and filmed."""
import math
import time
from app import App
from common import EXTRAS, PROPOSAL
from record import Recorder

# DIPs of the client area, following native/src/toolbar.cpp, rails.cpp, home.cpp and typing.cpp
HOME = (29, 26)
MENU = (-30, 26)
THEME = (-70, 26)
PAPER = (-212, 110)                     # in the theme chooser


def prepare():
    """Fills the recent files and picks the Paper theme."""
    for path in EXTRAS:
        App(path).close()
    app = App(PROPOSAL)
    app.click(*THEME)
    app.click(*PAPER)
    app.close()


def film():
    app = App()
    time.sleep(3.5)                         # the notice of where it resumed is gone
    recorder = Recorder(app.hwnd, app.size)
    app.log = log = recorder.timeline
    try:
        play(app, log)
    finally:
        recorder.stop()
        app.close()


def play(app, log):
    def look(x, y, zoom, seconds=0.9):
        log.camera(*app.frame_pixel(x, y), zoom, seconds)

    def wide(seconds=0.8):
        look(app.w / 2, app.h / 2, 1.0, seconds)

    mid = app.w / 2

    log.scene("Highlight and annotate")
    app.glide(mid, app.h * 0.6, seconds=0.4)
    app.wheel(5, seconds=0.8, after=0.2)    # to the summary
    app.key(ord("H"), after=0.2)
    look(mid - 90, 380, 1.3)
    app.drag((255, 272), (1022, 272), seconds=0.9, after=0.3)
    app.key(ord("D"), after=0.2)
    ring = [(314 + 82 * math.cos(a / 10), 371 + 25 * math.sin(a / 10)) for a in range(-25, 41, 3)]
    app.drag(*ring, seconds=0.8, after=0.8)     # around "in June"
    wide()
    app.key(ord("V"), after=0.2)

    log.scene("Sign without printing")
    app.key(35, after=0.6)                  # End: the last page
    app.click(26, 327, seconds=0.5, after=0.7)          # signatures
    app.click(mid - 200, 140, seconds=0.5, after=0.6)
    app.drag((637, 390), (410, 442), seconds=0.9, after=0.4)
    app.key(27, after=0.9)

    log.scene("Merge PDFs, with a preview")
    app.click(*MENU, seconds=0.5, after=0.4)
    app.click(-126, 133, seconds=0.4, after=0.8)
    app.drop(EXTRAS, after=0.3)
    log.hold(0.6)                           # the preview is built
    time.sleep(1.6)

    log.scene("Or write on a typewriter")
    app.click(44, 26, seconds=0.5, after=0.3)           # back to the document
    app.click(*HOME, seconds=0.3, after=0.5)
    app.click(mid + 360, 121, seconds=0.5, after=1.0)
    app.type("Dear Robin,\n", pace=0.08, sound=True, after=0.1)
    look(mid, app.h * 0.45, 1.25, 2.0)
    app.type("The boathouse is ours.", pace=0.08, sound=True, after=0.7)
    wide()
    app.click(-560, 27, seconds=0.5, after=1.0)         # light: ambient
    app.click(-440, 27, seconds=0.4, after=0.8)         # view: zoomed
    app.type("\nWe open in June.", pace=0.09, sound=True, after=1.4)
    log.end_scene()


if __name__ == "__main__":
    prepare()
    film()
