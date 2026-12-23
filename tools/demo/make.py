"""Makes the demo video of PDF Desk, filmed from the built app. From the repo root:

    python tools/demo/make.py

Needs native/build/pdfdesk.exe, ffmpeg 8 or newer, Microsoft Edge, Pillow and numpy. It opens the app on a
throwaway data folder and drives it with window messages; keep the mouse off that window while it films.
The video is written to native/build/demo/.
"""
import shutil
import content
import scenes
from common import FRAMES
from compose import compose

if __name__ == "__main__":
    if FRAMES.exists():
        shutil.rmtree(FRAMES)       # the last take's pictures, under native/build
    content.make()
    scenes.prepare()
    scenes.film()
    compose()
