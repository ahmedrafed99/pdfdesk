// The toolbars: one row while reading, plus the tool rows while editing, and the small panels that drop from them.
#include "app.h"
#include <commdlg.h>
#include <shlobj.h>
#include <cmath>

static const uint32_t SWATCHES[] = { 0x111111, 0x1d3fbf, 0xd62828, 0x15803d, 0xffd60a };
static const uint32_t MARKERS[] = { 0xffd60a, 0x3fbf72, 0x4c93e6, 0xdf63a4 };
constexpr float ROW = 53, SUB = 41, WIDE = 1300;

// editing adds a row of tools
float Window::barHeight() const {
    return mode == Mode::Edit && doc ? ROW + SUB : ROW;
}

// width of the current tool's options, 0 when there are none
float Window::styleWidth() {
    if (mode != Mode::Edit || !doc) return 0;
    Obj* o = byId(selected);
    bool text = o ? o->kind == Kind::Text : tool == Tool::Text;
    bool line = o ? o->kind == Kind::Draw : tool == Tool::Draw || tool == Tool::Highlight;
    float w = (text || line ? 205.0f : 0.0f) + (text ? 188.0f : 0.0f) + (line ? 170.0f : 0.0f) + (o ? 148.0f : 0.0f);
    return w ? w + 20 : 0;
}

// in narrow windows the options float over the top of the pages, so nothing shifts when they come and go
void Window::paintStylePanel(float top) {
    float w = styleWidth();
    if (!w || W >= WIDE) return;
    const Palette& p = palette();
    Box panel = box(sideWidth() + 12, top + 8, w, 44);
    fill(panel, p.bar, 10);
    stroke(panel, p.border, 10);
    hit(panel, nullptr, L"", IDC_ARROW);
    paintStyle(panel.left + 12, panel.top + 6);
}

void Window::paintToolbar() {
    const Palette& p = palette();
    float bottom = barHeight() - 1;
    Box all{ 0, 0, W, bottom };
    fill(all, p.bar);
    fill({ 0, bottom, W, bottom + 1 }, p.border);
    hit(all, nullptr, L"", IDC_ARROW);     // clicks on the bar do not reach the pages under it
    paintMainRow();
    if (mode == Mode::Edit && doc) paintEditRow(ROW);
    // how far into the document the reader is
    if (mode == Mode::Read && doc) {
        float range = contentH() - (H - barHeight());
        if (range > 0) fill({ 0, bottom, W * clampTo(scrollY / range, 0.0f, 1.0f), bottom + 2 }, settings.dark ? 0x8ab4f8 : p.accent);
    }
}

void Window::toggleTheme() {
    settings.dark = !settings.dark;
    saveSettings();
    for (auto w : all) w->themeChanged();
}

void Window::paintMainRow() {
    const Palette& p = palette();
    const float y = 10, h = 32;
    bool has = mode != Mode::Merge && doc;

    float x = 12;
    auto add = [&](const std::wstring& text, int flags, std::function<void()> action, const std::wstring& tipText = L"", float pad = 22) {
        float w = std::max(34.0f, measure(text, 13) + pad);
        button(box(x, y, w, h), text, flags, std::move(action), tipText);
        x += w + 6;
    };
    if (has) add(L"☰", FLAT | (settings.side ? ACTIVE : 0), [this] { toggleSide(); }, L"Sidebar: pages, contents, bookmarks");
    if (mode == Mode::Merge) {
        add(L"← Back", 0, [this] { setMode(Mode::Read); }, L"Back to reading (Esc)");
        label(L"Merge PDFs", { x + 6, y, x + 200, y + h }, p.text, Align::Left, 14, true);
    } else add(L"Open", 0, [this] { chooseAndOpen(); }, L"Open (Ctrl+O)");
    // without a document there is no ⋯ menu to reach merging from
    if (mode != Mode::Merge && !doc) add(L"Merge PDFs", 0, [this] { setMode(Mode::Merge); }, L"Join several PDFs");

    float r = W - 12;
    auto addRight = [&](const std::wstring& text, int flags, std::function<void()> action, const std::wstring& tipText, float w = 0) {
        if (!w) w = std::max(34.0f, measure(text, 13) + 22);
        button(box(r - w, y, w, h), text, flags, std::move(action), tipText);
        r -= w + 4;
    };
    if (!has) {
        addRight(settings.dark ? L"☀ Light" : L"🌙 Dark", 0, [this] { toggleTheme(); }, L"Light or dark mode");
        return;
    }

    // from the right: menu, editing, reading tools, then zoom
    addRight(L"⋯", FLAT | (menuOpen ? ACTIVE : 0), [this] { menuOpen = true; }, L"Print, merge, appearance, close", 36);
    r -= 6;
    bool editingMode = mode == Mode::Edit;
    addRight(editingMode ? L"✓ Done" : L"✎ Edit", editingMode ? PRIMARY : 0, [this] { setMode(mode == Mode::Edit ? Mode::Read : Mode::Edit); },
             editingMode ? L"Back to reading" : L"Write, draw, add images and signatures");
    r -= 4;
    markerAt = 0;
    if (mode == Mode::Read) {
        if (dirty()) addRight(L"Save PDF", PRIMARY, [this] { save(); }, L"Save a copy with your highlights (Ctrl+S)");
        addRight(L"Highlight", FLAT | (marking ? ACTIVE : 0), [this] { toggleMarking(); }, L"Highlight text (H)");
        markerAt = r + 4;
    }
    int page = currentPage();
    addRight(marked(page) ? L"★" : L"☆", FLAT | (marked(page) ? ACTIVE : 0), [this] { toggleMark(currentPage()); }, L"Bookmark this page (Ctrl+B)", 34);
    addRight(L"Find", FLAT | (findOpen ? ACTIVE : 0), [this] { findOpen ? closeFind() : openFind(); }, L"Find (Ctrl+F)");
    r -= 8;
    fill({ r, y + 6, r + 1, y + h - 6 }, p.border);
    r -= 11;
    addRight(L"⛶", FLAT | (fullscreen ? ACTIVE : 0), [this] { toggleFullscreen(); }, fullscreen ? L"Leave full screen (F11)" : L"Full screen (F11)", 34);
    addRight(L"+", FLAT, [this] { setZoom(zoom * 1.2f); }, L"Zoom in", 30);
    addRight(std::to_wstring((int)std::lround(zoom * 100)) + L"%", FLAT, [this] { setZoom(0, true); }, L"Fit to width", 54);
    addRight(L"−", FLAT, [this] { setZoom(zoom / 1.2f); }, L"Zoom out", 30);

    // the page number sits in the middle when there is room for it
    std::wstring count = L"/ " + std::to_wstring(doc->count());
    float cw = measure(count, 12) + 4, pw = 40 + 54 + cw;
    float at = clampTo((W - pw) / 2, x, std::max(x, r - pw - 6));
    label(L"Page", box(at, y, 34, h), p.muted, Align::Right, 12);
    makeEdit(pageEdit, ES_CENTER | ES_NUMBER);
    if (GetFocus() != pageEdit.hwnd) {
        std::wstring shown = std::to_wstring(page + 1);
        if (textIn(pageEdit) != shown) SetWindowTextW(pageEdit.hwnd, shown.c_str());
    }
    if (!signOpen && !passDone) place(pageEdit, box(at + 40, y + 4, 48, h - 8));
    label(count, box(at + 94, y, cw, h), p.muted, Align::Left, 12);
}

void Window::paintEditRow(float top) {
    const Palette& p = palette();
    fill({ 0, top - 1, W, top }, p.border);
    const float y = top + 4, h = 32;

    static const wchar_t* names[] = { L"Select", L"Text", L"Draw", L"Highlight", L"Eraser" };
    static const wchar_t* tips[] = { L"Select and move (V)", L"Write text (T)", L"Draw (D)", L"Highlight (H)", L"Erase drawings (E)" };
    float widths[5], total = 6;
    for (int i = 0; i < 5; i++) total += (widths[i] = measure(names[i], 13, true) + 18) + 2;
    float x = 12;
    fill(box(x, y - 1, total, h + 2), settings.dark ? p.back : 0xf0f1f5, 9);
    float tx = x + 4;
    for (int i = 0; i < 5; i++) {
        button(box(tx, y + 2, widths[i], h - 4), names[i], FLAT | (tool == (Tool)i ? ACTIVE : 0), [this, i] { setTool((Tool)i); }, tips[i]);
        tx += widths[i] + 2;
    }
    x += total + 8;
    auto addTool = [&](const std::wstring& s, std::function<void()> action, const std::wstring& tipText) {
        float w = measure(s, 13) + 22;
        button(box(x, y, w, h), s, 0, std::move(action), tipText);
        x += w + 6;
    };
    addTool(L"Image", [this] { chooseImage(); }, L"Add an image");
    addTool(L"Signatures", [this] { openSignatures(); }, L"Your saved signatures");

    float r = W - 12;
    auto addRight = [&](const std::wstring& s, int flags, std::function<void()> action, const std::wstring& tipText) {
        float w = std::max(34.0f, measure(s, 13) + 22);
        button(box(r - w, y, w, h), s, flags, std::move(action), tipText);
        r -= w + 4;
    };
    addRight(L"Save PDF", PRIMARY, [this] { save(); }, L"Save a copy (Ctrl+S)");
    r -= 6;
    addRight(L"↷", FLAT | (redoStack.empty() ? DISABLED : 0), [this] { undo(true); }, L"Redo (Ctrl+Y)");
    addRight(L"↶", FLAT | (undoStack.empty() ? DISABLED : 0), [this] { undo(false); }, L"Undo (Ctrl+Z)");

    if (W >= WIDE) paintStyle(x + 14, y);
}

// colour, font, size and thickness of the current tool or the selected object
void Window::paintStyle(float x, float y) {
    const Palette& p = palette();
    const float h = 32;
    Obj* o = byId(selected);
    Tool kind = tool;
    if (o) kind = o->kind == Kind::Text ? Tool::Text : o->kind == Kind::Draw ? (o->highlight ? Tool::Highlight : Tool::Draw) : Tool::Select;
    Style* defaults = kind == Tool::Text ? &settings.text : kind == Tool::Draw ? &settings.draw : kind == Tool::Highlight ? &settings.highlight : nullptr;
    Style now = defaults ? *defaults : Style{};
    if (o && o->kind != Kind::Image) now = { o->color, o->font, o->size, o->bold, o->width };

    auto text = [&](const std::wstring& s, uint32_t color) {
        float w = measure(s, 12);
        label(s, box(x, y, w + 2, h), color, Align::Left, 12);
        x += w + 7;
    };
    auto add = [&](const std::wstring& s, int flags, std::function<void()> action, const std::wstring& tipText, float w = 0) {
        if (!w) w = measure(s, 12) + 20;
        button(box(x, y + 4, w, h - 8), s, flags | SMALL, std::move(action), tipText);
        x += w + 5;
    };

    if (defaults) {
        text(L"Color", p.text);
        for (uint32_t color : SWATCHES) {
            swatch({ x + 9, y + h / 2 }, color, now.color == color, [this, color] {
                applyStyle([color](Style& s) { s.color = color; }, [color](Obj& q) { q.color = color; }, true);
            });
            x += 23;
        }
        Box custom = box(x + 2, y + 7, 26, h - 14);
        fill(custom, now.color, 4);
        stroke(custom, p.border, 4);
        hit(custom, [this, color = now.color](Pt) {
            static COLORREF own[16];
            CHOOSECOLORW cc{ sizeof cc };
            cc.hwndOwner = hwnd;
            cc.rgbResult = RGB((color >> 16) & 255, (color >> 8) & 255, color & 255);
            cc.lpCustColors = own;
            cc.Flags = CC_RGBINIT | CC_FULLOPEN;
            if (!ChooseColorW(&cc)) return;
            uint32_t chosen = (GetRValue(cc.rgbResult) << 16) | (GetGValue(cc.rgbResult) << 8) | GetBValue(cc.rgbResult);
            applyStyle([chosen](Style& s) { s.color = chosen; }, [chosen](Obj& q) { q.color = chosen; }, true);
        }, L"Custom colour");
        x += 40;
    }
    if (kind == Tool::Text) {
        add(std::wstring(fontOf(now.font).label) + L"  ▾", 0, [this, current = now.font] {
            HMENU menu = CreatePopupMenu();
            for (int i = 0; i < FONT_COUNT; i++) AppendMenuW(menu, MF_STRING | (i == current ? MF_CHECKED : 0), i + 1, fontOf(i).label);
            POINT at;
            GetCursorPos(&at);
            int chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, at.x, at.y, 0, hwnd, nullptr);
            DestroyMenu(menu);
            if (chosen) applyStyle([chosen](Style& s) { s.font = chosen - 1; }, [chosen](Obj& q) { q.font = chosen - 1; }, true);
        }, L"Font");
        auto resize = [this, size = now.size](float by) {
            float next = clampTo(std::round(size) + by, 6.0f, 144.0f);
            applyStyle([next](Style& s) { s.size = next; }, [next](Obj& q) { q.size = next; }, true);
        };
        x += 6;
        add(L"−", 0, [resize] { resize(-1); }, L"Smaller text", 26);
        wchar_t sizeText[16];
        swprintf_s(sizeText, L"%g", now.size);
        label(sizeText, box(x - 3, y, 34, h), p.text, Align::Center, 12);
        x += 33;
        add(L"+", 0, [resize] { resize(1); }, L"Larger text", 26);
        add(L"B", now.bold ? ACTIVE : 0, [this, bold = !now.bold] {
            applyStyle([bold](Style& s) { s.bold = bold; }, [bold](Obj& q) { q.bold = bold; }, true);
        }, L"Bold", 30);
    }
    if (kind == Tool::Draw || kind == Tool::Highlight) {
        text(L"Thickness", p.text);
        slider(box(x, y + 6, 110, h - 12), now.width, 1, 30, [this](float v, bool final) {
            v = std::round(v * 2) / 2;
            applyStyle([v](Style& s) { s.width = v; }, [v](Obj& q) { q.width = v; }, final);
        });
        x += 116;
        wchar_t s[16];
        swprintf_s(s, L"%g", std::round(now.width * 10) / 10);
        text(s, p.muted);
    }
    if (o) {
        x += 4;
        add(L"Duplicate", 0, [this] { duplicate(); }, L"Duplicate (Ctrl+D)");
        add(L"Delete", DANGER, [this] { deleteSelected(); }, L"Delete (Del)");
    }
}

void Window::swatch(Pt centre, uint32_t color, bool on, std::function<void()> action) {
    const Palette& p = palette();
    D2D1_POINT_2F c{ centre.x, centre.y };
    brush->SetColor(ColorF(color));
    rt->FillEllipse(D2D1::Ellipse(c, 8, 8), brush);
    brush->SetColor(ColorF(on ? (settings.dark ? 0xd6d6d6 : p.accent) : p.border));
    rt->DrawEllipse(D2D1::Ellipse(c, 10, 10), brush, on ? 2.0f : 1.0f);
    hit(box(centre.x - 11, centre.y - 11, 22, 22), [action = std::move(action)](Pt) { action(); });
}

// the highlighter colours, under the Highlight button while it is on
void Window::paintMarkers(float top) {
    if (mode != Mode::Read || !marking || !markerAt) return;
    const Palette& p = palette();
    Box panel = box(markerAt - 4, top + 8, 108, 34);
    fill(panel, p.bar, 10);
    stroke(panel, p.border, 10);
    hit(panel, nullptr, L"", IDC_ARROW);
    float x = panel.left + 18;
    for (uint32_t color : MARKERS) {
        swatch({ x, panel.top + 17 }, color, settings.highlight.color == color, [this, color] {
            settings.highlight.color = color;
            saveSettings();
            invalidate();
        });
        x += 24;
    }
}

// drawn by hand so that it follows the dark theme
void Window::paintMenu() {
    if (!menuOpen) return;
    if (mode == Mode::Merge || !doc) { menuOpen = false; return; }
    const Palette& p = palette();
    struct Item { std::wstring text, keys; std::function<void()> action; };
    std::vector<Item> items;
    items.push_back({ L"Print…", L"Ctrl+P", [this] { print(); } });
    // a merge result that was never saved has no file to show
    if (!docPath.empty()) items.push_back({ L"Show in File Explorer", L"", [this] {
        PIDLIST_ABSOLUTE file = fileExists(docPath) ? ILCreateFromPathW(docPath.c_str()) : nullptr;
        bool ok = file && SUCCEEDED(SHOpenFolderAndSelectItems(file, 0, nullptr, 0));
        ILFree(file);
        if (!ok) toast(L"Could not find the file. Was it moved or deleted?", true);
    } });
    items.push_back({ L"Merge PDFs…", L"", [this] { setMode(Mode::Merge); } });
    if (settings.dark) items.push_back({ settings.darkPages ? L"✓ Dark pages" : L"Dark pages", L"", [] {
        settings.darkPages = !settings.darkPages;
        saveSettings();
        for (auto w : all) w->themeChanged();
    } });
    items.push_back({ settings.dark ? L"Light mode" : L"Dark mode", L"", [this] { toggleTheme(); } });
    items.push_back({ L"Close document", L"", [this] {
        if (dirty() && MessageBoxW(hwnd, L"Edits that have not been saved will be lost.\n\nClose this document without saving?",
                                   L"PDF Tools", MB_ICONWARNING | MB_OKCANCEL | MB_DEFBUTTON2) != IDOK) return;
        closeDocument();
        rememberLast(L"");             // closed on purpose: do not bring it back
    } });

    hit({ 0, 0, W, H }, [this](Pt) { menuOpen = false; }, L"", IDC_ARROW);
    Box panel = box(W - 232, ROW - 5, 220, items.size() * 34.0f + 12);
    fill(panel, settings.dark ? 0x161616 : p.bar, 10);
    stroke(panel, p.border, 10);
    hit(panel, nullptr, L"", IDC_ARROW);
    float y = panel.top + 6;
    for (auto& item : items) {
        Box row = box(panel.left + 6, y, 208, 34);
        if (inside(row, mouse)) fill(row, p.hover, 6);
        label(item.text, { row.left + 10, row.top, row.right, row.bottom }, p.text, Align::Left);
        label(item.keys, { row.left, row.top, row.right - 10, row.bottom }, p.muted, Align::Right, 12);
        hit(row, [this, row, action = item.action](Pt) {
            drag.up = [this, row, action](Pt at) {
                if (!inside(row, at)) return;
                menuOpen = false;
                action();
            };
        });
        y += 34;
    }
}
