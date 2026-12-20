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
| `src/window.cpp`, `src/toolbar.cpp` | window and input; toolbars and menus |
| `src/editor.cpp` | pages, tools, text editing, saving |
| `src/reader.cpp` | sidebar, find, selection, links, printing |
| `src/signatures.cpp`, `src/merge.cpp` | signatures and the merge screen |
| `src/theme.cpp` | themes, the font, paper texture, pencil, the theme chooser |
| `src/session.cpp`, `src/main.cpp` | autosave and recovery, startup |
| `tests/` | headless tests of the PDF core |

The **Aa** button picks one of four themes: Paper, Pencil, Night paper or Black.
Themes only change what is on screen: saved and printed PDFs keep their own colours and smooth lines.

Each PDF reopens where it was last read, and starting the app on its own reopens the last PDF.

Settings, signatures, bookmarks, reading positions and autosaves are kept in `%LOCALAPPDATA%\PDFDesk`
(or in the folder named by `PDFDESK_DATA`). The app's names are in `src/name.h`.
