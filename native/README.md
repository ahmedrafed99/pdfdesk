# PDF Desk

PDF reader, editor and merger for Windows, written in C++ with Win32, Direct2D and
[PDFium](https://pdfium.googlesource.com/pdfium/). No browser engine and no runtime to install.

## Build

Needs Visual Studio with the C++ tools. From the repo root:

```powershell
powershell -ExecutionPolicy Bypass -File tools/build-native.ps1 -Test -Installer
```

The first build downloads a pinned PDFium (`tools/fetch-pdfium.ps1`, checksum verified).
The Literata font built into the exe is in `res/fonts`, trimmed from the original by `tools/make-font.py`.
Output is in `native/build/`: `pdfdesk.exe` and `pdfium.dll` must stay together.
`-Installer` needs NSIS and produces `PDF-Desk-Setup.exe`.

## Layout

| File | Contents |
|---|---|
| `src/util`, `src/model`, `src/pdf` | files and images, the added objects, everything that calls PDFium |
| `src/window.cpp`, `src/toolbar.cpp` | window and input; the top bar and its menu |
| `src/rails.cpp`, `src/stylebar.cpp`, `src/icons.cpp`, `src/colorpicker.cpp` | the tool and navigation rails, the options of a tool, the button icons, the colour picker |
| `src/editor.cpp` | pages, tools, text editing, saving |
| `src/reader.cpp` | side panel, find, selection, links, printing |
| `src/home.cpp`, `src/recent.cpp` | the home screen and the list of recent files |
| `src/signatures.cpp`, `src/merge.cpp` | signatures and the merge screen |
| `src/typewriter*`, `src/typing.cpp` | the typewriter: text and keys, the picture, the light, the sounds, and its place in the window |
| `src/theme.cpp` | themes, the font, paper texture, pencil, the theme chooser |
| `src/session.cpp`, `src/main.cpp` | autosave and recovery, startup |
| `tests/` | headless tests of the PDF core |

A document has its tools on the left and its pages, contents, bookmarks, page number and zoom on the right.
There is no separate edit mode: the selection tool reads (selects text, follows links) and moves what was added.

The **Aa** button picks one of four themes: Paper, Pencil, Night paper or Black.
Themes only change what is on screen: saved and printed PDFs keep their own colours and smooth lines.

**Typewriter** on the home screen is for writing, on one of two machines. The minimal one is drawn by the app and needs
only `res/typewriter` (paper and sounds). The classic one's pictures, `res/typewriter-classic`, are not installed: the
app downloads them as one pack from a GitHub release. `python tools/typewriter/make_addon.py` makes the pack
(`native/build/classic.typewriter`) and `src/typewriter_addon.h`, which holds its address, size and fingerprint; attach
the pack to the release named there. Set `PDFDESK_ADDON_URL` to download it from somewhere else while testing.

The classic's pictures are rendered ahead of time, so the app only draws flat images. To redo them, with
Blender and ffmpeg installed, run from the repo root:

```powershell
python tools/typewriter/fetch_assets.py
python tools/typewriter/cut_sounds.py
blender -b -P tools/typewriter/render_open.py -- open 100 64
blender -b -P tools/typewriter/render_close.py -- close 100 64
python tools/typewriter/pack.py
```

Each PDF reopens where it was last read, and starting the app on its own reopens the last PDF.

Settings, signatures, bookmarks, reading positions and autosaves are kept in `%LOCALAPPDATA%\PDFDesk`
(or in the folder named by `PDFDESK_DATA`). The app's names are in `src/name.h`.
