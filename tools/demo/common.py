"""Folders and sizes shared by the demo video scripts (see make.py)."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "native" / "build"
EXE = BUILD / "pdfdesk.exe"
FONTS = ROOT / "native" / "res" / "fonts"
SOUNDS = BUILD / "typewriter" / "sound"

WORK = BUILD / "demo"           # everything the demo makes; git-ignored
CONTENT = WORK / "content"      # the made-up documents shown in the video
DATA = WORK / "data"            # the app's data folder while filming: never the real one
FRAMES = WORK / "frames"
TIMELINE = WORK / "timeline.json"
VIDEO = WORK / "pdfdesk-demo.mp4"

PROPOSAL = CONTENT / "Harbour Studio proposal.pdf"
EXTRAS = [CONTENT / "Floor plan.pdf", CONTENT / "Cost estimate.pdf"]

CLIENT = (1600, 900)            # the filmed area of the app's window, in screen pixels
FPS = 30
