# PDF Desk

A small PDF app for Windows: read, mark up, sign, merge and write. Your files and signatures stay on your computer;
nothing is uploaded.

## Install

Run `PDF-Desk-Setup.exe` (see [building it](native/README.md#build)). It installs for your user only and adds
PDF Desk to **Open with** for PDF files, without taking over your default PDF app.

## Open a PDF

On the home screen choose **Open a PDF**, drop a file anywhere on the window, or press `Ctrl+O`. Recent files are
listed underneath; `✕` on a card removes it from the list (the file itself is not touched).
A second document opens in its own window, and `Ctrl+N` opens an empty one.

A PDF reopens where you last read it, and starting the app on its own brings back the last one.

## Read

- **Panels** (right side): page thumbnails, the table of contents and your bookmarks.
- **Move**: scroll, arrow keys, `Page Up` / `Page Down`, `Space`, `Home` / `End`, or type a page number.
- **Zoom**: `Ctrl` + scroll, `Ctrl` `+` / `-`, and `Ctrl+0` to fit the width.
- **Find**: `Ctrl+F`, then `Enter` / `Shift+Enter` for the next and previous match.
- **Full screen**: `F11`.
- **Bookmarks**: `Ctrl+B` bookmarks the page. Rename or remove it in the bookmarks panel.

## Select, highlight and write

The tools are on the left.

| Tool | Key | What it does |
|---|---|---|
| Select | `V` | Select text, follow links, move and resize what you added |
| Highlight | `H` | Drag over text to mark it; drag elsewhere to draw with the marker |
| Draw | `D` | Freehand pen |
| Text | `T` | Click the page and type |
| Erase | `E` | Remove drawings |
| Image | | Add a picture from a file (or paste one with `Ctrl+V`) |
| Signature | | Place a saved signature |

Selecting text shows a small bar with highlight colours, **Copy**, **Find** and **Bookmark**. Double-click selects a
word, triple-click a line, and `Ctrl+A` everything.

Each tool has its own colour and size. A text box carries its own bar right under it (colour, font, bold, size,
duplicate, delete), and `Ctrl+[` / `Ctrl+]` change its size while you type. What you added can be moved, recoloured, duplicated (`Ctrl+D`) or deleted
(`Del`); `Ctrl+Z` and `Ctrl+Y` undo and redo. PDF Desk adds to a page; it does not rewrite the text already in it.

## Sign

Open **Signatures** (home screen or the left rail). Either upload a photo or scan of your signature, which can have
its paper background removed, or draw one. It is saved for next time: click it to put it on the current page, then
drag it into place.

## Merge

Choose **Merge PDFs**, then add or drop the files. Drag to reorder, rotate or remove each one, and check the preview
beside the list. **Merge & Save** writes a new file; **Merge & Open** opens the result first. Your original files
stay as they are. Starting a merge from an open document also lets you insert the other files at its start, end or
after a chosen page.

## Typewriter

**Typewriter** on the home screen is for writing a new page. There are two to choose from:

| Minimal, included | Classic, downloaded when you press **Get** |
|---|---|
| ![A sheet lit by a beam, with a strike post on a rail](native/res/previews/minimal.jpg) | ![An old typewriter's ribbon, typebars and paper](native/res/previews/classic.jpg) |

The classic is about 6 MB. The app downloads it from this project's releases the one time you ask for it, and checks
it arrived intact.

The controls sit under the machine, step aside while you type and come back when you move the mouse.

| Control | What it does |
|---|---|
| Change typewriter | minimal or classic |
| Font | typewriter, Literata |
| View (classic) | the whole machine, or zoomed in (`Esc` zooms out) |
| Light (classic) | focused, ambient |
| Light (minimal) | sliders for the beam's intensity, width and softness |
| Sound | on, off |
| New sheet | discards this sheet (asks you to press twice) |
| **Save as PDF** (`Ctrl+S`) | turns the sheet into a new A4 PDF; its text can still be edited before you save |

The sheet is kept as you type.

## Save and print

- **Save** (`Ctrl+S`) writes the file itself. Everything you added can still be changed or removed when you open it
  again. Other PDF programs show it, and can remove it too.
- **Save engraved** (`Ctrl+Shift+S`) writes a copy to send, `name (engraved).pdf`: your additions become part of the
  page. A professional PDF editor can still alter a page; this is not a certificate signature.
- **Print** (`Ctrl+P`), **Show in File Explorer** and **Close document** are in the `⋯` menu.
- Unsaved changes are autosaved and offered back after a crash or a shutdown.

## Themes

The **Aa** button picks Paper, Pencil, Night paper or Black. Themes change the screen only: saved and printed PDFs
keep their own colours.

## Where your data is

Settings, signatures, bookmarks, reading positions and autosaves are in `%LOCALAPPDATA%\PDFDesk`.

## Developers and licence

Building and the code layout: [native/README.md](native/README.md). Licence: [LICENSE](LICENSE).
