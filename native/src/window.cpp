// The window frame: drawing helpers, toolbar, password prompt and input routing.
#include "app.h"
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <cmath>
#include <cwctype>

std::vector<Window*> Window::all;

static const uint32_t SWATCHES[] = { 0x111111, 0x1d3fbf, 0xd62828, 0x15803d, 0xffd60a };

const Palette& palette() {
    static const Palette light{ 0xe9ebf0, 0xffffff, 0xdfe2e8, 0x1a1a2e, 0x777d8c, 0xffffff, 0xf5f4ff, 0x5b50f0, 0x4a40d8, 0xffffff, 0xffffff };
    static const Palette dark{ 0x000000, 0x000000, 0x262626, 0xa6a6a6, 0x666666, 0x080808, 0x151515, 0x3a3a3a, 0x4a4a4a, 0xeeeeee, 0x000000 };
    return settings.dark ? dark : light;
}

Window* Window::create(bool restoreMerge) {
    static bool registered = false;
    HINSTANCE instance = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{ sizeof wc };
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = &Window::proc;
        wc.hInstance = instance;
        wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"PDFToolsNativeWindow";
        RegisterClassExW(&wc);
        registered = true;
    }
    auto w = new Window();
    UINT dpi = GetDpiForSystem();
    int cascade = (int)(all.size() % 8) * 28;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int width = std::min<int>(MulDiv(settings.winW, dpi, 96), work.right - work.left);
    int height = std::min<int>(MulDiv(settings.winH, dpi, 96), work.bottom - work.top);
    int x = std::max<int>(work.left, work.left + (work.right - work.left - width) / 2 + cascade);
    int y = std::max<int>(work.top, work.top + (work.bottom - work.top - height) / 2 + cascade);
    CreateWindowExW(0, L"PDFToolsNativeWindow", L"PDF Tools", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                    x, y, width, height, nullptr, nullptr, instance, w);
    if (!w->hwnd) { delete w; return nullptr; }
    all.push_back(w);
    DragAcceptFiles(w->hwnd, TRUE);
    w->themeChanged();
    if (restoreMerge) w->restoreMergeList();
    ShowWindow(w->hwnd, SW_SHOW);
    SetForegroundWindow(w->hwnd);
    return w;
}

Window::~Window() {
    dropTarget();
    for (auto& s : signatures) release(s.bitmap);
    if (editFont) DeleteObject(editFont);
    if (editBrush) DeleteObject(editBrush);
}

void Window::focus() {
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
    SetForegroundWindow(hwnd);
}

void Window::themeChanged() {
    BOOL dark = settings.dark;
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    if (editBrush) DeleteObject(editBrush);
    COLORREF c = palette().field;
    editBrush = CreateSolidBrush(RGB((c >> 16) & 255, (c >> 8) & 255, c & 255));
    dropTiles();
    for (auto& a : assetBitmaps) release(a.second);
    assetBitmaps.clear();
    for (auto& t : thumbs) release(t.second);
    thumbs.clear();
    for (auto& i : items) release(i->thumb);
    InvalidateRect(hwnd, nullptr, TRUE);
    for (EditBox* e : { &pageEdit, &findEdit, &nameEdit, &passEdit, &markEdit })
        if (e->hwnd) InvalidateRect(e->hwnd, nullptr, TRUE);
}

/* ================= Device ================= */
bool Window::ensureTarget() {
    if (rt) return true;
    RECT r;
    GetClientRect(hwnd, &r);
    // software rendering: keeps the graphics driver out of the process, which saves tens of megabytes
    auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE);
    auto size = D2D1::SizeU(std::max(1L, r.right), std::max(1L, r.bottom));
    if (FAILED(d2dFactory()->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(hwnd, size), &rt))) return false;
    rt->SetDpi(96 * scale, 96 * scale);
    rt->CreateSolidColorBrush(ColorF(0), &brush);
    return true;
}

void Window::dropTarget() {
    dropTiles();
    for (auto& a : assetBitmaps) release(a.second);
    assetBitmaps.clear();
    for (auto& t : thumbs) release(t.second);
    thumbs.clear();
    for (auto& i : items) release(i->thumb);
    for (auto& s : signatures) release(s.bitmap);
    release(signPreview);
    release(brush);
    release(rt);
}

/* ================= Drawing helpers ================= */
void Window::fill(const Box& b, uint32_t color, float radius, float alpha) {
    brush->SetColor(ColorF(color, alpha));
    if (radius > 0) rt->FillRoundedRectangle(D2D1::RoundedRect(b, radius, radius), brush);
    else rt->FillRectangle(b, brush);
}

void Window::stroke(const Box& b, uint32_t color, float radius, float width, bool dashed) {
    static ID2D1StrokeStyle* dash = [] {
        ID2D1StrokeStyle* s = nullptr;
        auto p = D2D1::StrokeStyleProperties();
        p.dashStyle = D2D1_DASH_STYLE_DASH;
        d2dFactory()->CreateStrokeStyle(p, nullptr, 0, &s);
        return s;
    }();
    brush->SetColor(ColorF(color));
    if (radius > 0) rt->DrawRoundedRectangle(D2D1::RoundedRect(b, radius, radius), brush, width, dashed ? dash : nullptr);
    else rt->DrawRectangle(b, brush, width, dashed ? dash : nullptr);
}

static IDWriteTextFormat* uiFormat(float size, bool bold) {
    static std::map<std::pair<int, bool>, IDWriteTextFormat*> cache;
    auto& f = cache[{ (int)(size * 10), bold }];
    if (!f) {
        writeFactory()->CreateTextFormat(L"Segoe UI", nullptr, bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &f);
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        DWRITE_TRIMMING trim{ DWRITE_TRIMMING_GRANULARITY_CHARACTER };
        IDWriteInlineObject* dots = nullptr;
        writeFactory()->CreateEllipsisTrimmingSign(f, &dots);
        f->SetTrimming(&trim, dots);
    }
    return f;
}

void Window::label(const std::wstring& s, const Box& b, uint32_t color, Align align, float size, bool bold) {
    if (s.empty() || b.right <= b.left) return;
    auto f = uiFormat(size, bold);
    f->SetTextAlignment(align == Align::Left ? DWRITE_TEXT_ALIGNMENT_LEADING
        : align == Align::Center ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_TRAILING);
    brush->SetColor(ColorF(color));
    rt->DrawText(s.c_str(), (UINT32)s.size(), f, b, brush,
                 (D2D1_DRAW_TEXT_OPTIONS)(D2D1_DRAW_TEXT_OPTIONS_CLIP | D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT));
}

float Window::measure(const std::wstring& s, float size, bool bold) {
    Com<IDWriteTextLayout> layout;
    if (FAILED(writeFactory()->CreateTextLayout(s.c_str(), (UINT32)s.size(), uiFormat(size, bold), 4000, 40, &layout))) return 0;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    return std::ceil(m.widthIncludingTrailingWhitespace);
}

void Window::hit(const Box& b, std::function<void(Pt)> down, const std::wstring& tipText, LPCWSTR cursor) {
    hits.push_back({ b, std::move(down), tipText, cursor });
}

void Window::button(const Box& b, const std::wstring& text, int flags, std::function<void()> action, const std::wstring& tipText) {
    const Palette& p = palette();
    bool disabled = flags & DISABLED, solid = flags & (PRIMARY | ACTIVE), hover = !disabled && !drag && inside(b, mouse);
    uint32_t back = solid ? (hover ? p.accentHover : p.accent) : hover ? p.hover : p.field;
    uint32_t ink = solid ? p.onAccent : p.text;
    if (hover && (flags & DANGER)) ink = 0xdc2626;
    if (disabled) ink = p.muted;
    if (!(flags & FLAT) || solid || hover) fill(b, back, 7);
    if (!(flags & FLAT) && !solid) stroke(b, hover ? ((flags & DANGER) ? 0xdc2626 : settings.dark ? 0x555555 : p.accent) : p.border, 7);
    label(text, { b.left + 2, b.top, b.right - 2, b.bottom - 1 }, ink, Align::Center, (flags & SMALL) ? 12.0f : 13.0f, solid);
    hit(b, [this, b, action = std::move(action), disabled](Pt) {
        if (disabled) return;
        drag.up = [b, action](Pt at) { if (inside(b, at)) action(); };
    }, tipText, disabled ? IDC_ARROW : IDC_HAND);
}

void Window::slider(const Box& b, float value, float lo, float hi, std::function<void(float, bool)> change) {
    float mid = (b.top + b.bottom) / 2, t = clampTo((value - lo) / (hi - lo), 0.0f, 1.0f);
    float x = b.left + 7 + t * (widthOf(b) - 14);
    uint32_t on = settings.dark ? 0x888888 : palette().accent;
    fill({ b.left, mid - 2, b.right, mid + 2 }, palette().border, 2);
    fill({ b.left, mid - 2, x, mid + 2 }, on, 2);
    brush->SetColor(ColorF(on));
    rt->FillEllipse(D2D1::Ellipse({ x, mid }, 7, 7), brush);
    hit(b, [this, b, lo, hi, change](Pt at) {
        auto valueAt = [b, lo, hi](Pt p) { return lo + clampTo((p.x - b.left - 7) / (widthOf(b) - 14), 0.0f, 1.0f) * (hi - lo); };
        change(valueAt(at), false);
        drag.move = [change, valueAt](Pt p) { change(valueAt(p), false); };
        drag.up = [change, valueAt](Pt p) { change(valueAt(p), true); };
    });
}

void Window::scrollbar(const Box& track, float content, float viewSize, float& scroll) {
    bool vertical = heightOf(track) > widthOf(track);
    float length = vertical ? heightOf(track) : widthOf(track);
    if (content <= viewSize + 0.5f || length < 40) return;
    float thumb = std::max(36.0f, length * viewSize / content);
    float range = content - viewSize, at = clampTo(scroll / range, 0.0f, 1.0f) * (length - thumb);
    Box t = vertical ? box(track.left + 2, track.top + at, widthOf(track) - 4, thumb)
                     : box(track.left + at, track.top + 2, thumb, heightOf(track) - 4);
    fill(t, settings.dark ? 0x2e2e2e : 0x9aa0ad, 4, inside(track, mouse) ? 0.9f : 0.65f);
    hit(track, [this, t, &scroll, vertical, length, thumb, range, track](Pt p) {
        float coordinate = vertical ? p.y : p.x;
        if (!inside(t, p)) scroll = clampTo((coordinate - (vertical ? track.top : track.left) - thumb / 2) / (length - thumb) * range, 0.0f, range);
        float from = coordinate, start = scroll;
        drag.move = [this, &scroll, vertical, from, start, length, thumb, range](Pt q) {
            scroll = clampTo(start + ((vertical ? q.y : q.x) - from) * range / (length - thumb), 0.0f, range);
            invalidate();
        };
        drag.up = [](Pt) {};
        invalidate();
    }, L"", IDC_ARROW);
}

/* ================= Edit controls ================= */
LRESULT CALLBACK Window::editProc(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR ref) {
    Window* self = reinterpret_cast<Window*>(ref);
    bool ctrl = GetKeyState(VK_CONTROL) < 0;
    if (msg == WM_KEYDOWN) {
        if (h == self->findEdit.hwnd) {
            if (w == VK_RETURN || w == VK_F3) { self->stepFind(GetKeyState(VK_SHIFT) < 0 ? -1 : 1); return 0; }
            if (w == VK_ESCAPE) { self->closeFind(); SetFocus(self->hwnd); return 0; }
        } else if (h == self->pageEdit.hwnd) {
            if (w == VK_RETURN) { self->goToPage(_wtoi(self->textIn(self->pageEdit).c_str()) - 1); SetFocus(self->hwnd); return 0; }
            if (w == VK_ESCAPE) { SetFocus(self->hwnd); return 0; }
        } else if (h == self->passEdit.hwnd) {
            if (w == VK_RETURN) { self->answerPassword(true); return 0; }
            if (w == VK_ESCAPE) { self->answerPassword(false); return 0; }
        } else if (h == self->nameEdit.hwnd) {
            if (w == VK_RETURN) { self->saveSignature(); return 0; }
            if (w == VK_ESCAPE) { self->closeSignatures(); return 0; }
        } else if (h == self->markEdit.hwnd) {
            if (w == VK_RETURN) { self->finishRename(true); SetFocus(self->hwnd); return 0; }
            if (w == VK_ESCAPE) { self->finishRename(false); SetFocus(self->hwnd); return 0; }
        }
        if (ctrl && w == 'A') { SendMessageW(h, EM_SETSEL, 0, -1); return 0; }
        if (ctrl && (w == 'F' || w == 'O' || w == 'S' || w == 'P' || w == 'N' || w == 'W') && !self->signOpen && !self->passDone) {
            SetFocus(self->hwnd);
            self->key(w);
            return 0;
        }
    }
    // single line edits beep on these
    if (msg == WM_CHAR && (w == L'\r' || w == 27 || w == 1)) return 0;
    if (msg == WM_KILLFOCUS && h == self->markEdit.hwnd) self->finishRename(true);
    return DefSubclassProc(h, msg, w, l);
}

HWND Window::makeEdit(EditBox& e, DWORD style) {
    if (e.hwnd) return e.hwnd;
    e.hwnd = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL | style, 0, 0, 10, 10, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    SetWindowSubclass(e.hwnd, &Window::editProc, 1, reinterpret_cast<DWORD_PTR>(this));
    SendMessageW(e.hwnd, WM_SETFONT, (WPARAM)editFont, FALSE);
    return e.hwnd;
}

// draws a field frame and puts the real edit control inside it
void Window::place(EditBox& e, const Box& b) {
    fill(b, palette().field, 6);
    stroke(b, palette().border, 6);
    float textHeight = 18;
    float mid = (b.top + b.bottom) / 2;
    RECT r{ (LONG)((b.left + 7) * scale), (LONG)((mid - textHeight / 2) * scale),
            (LONG)((b.right - 7) * scale), (LONG)((mid + textHeight / 2) * scale) };
    e.used = true;
    if (!e.shown || !EqualRect(&r, &e.at)) {
        e.at = r;
        e.shown = true;
        SetWindowPos(e.hwnd, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    }
}

std::wstring Window::textIn(const EditBox& e) const {
    if (!e.hwnd) return {};
    int n = GetWindowTextLengthW(e.hwnd);
    std::wstring s(n + 1, 0);
    GetWindowTextW(e.hwnd, s.data(), n + 1);
    s.resize(n);
    return s;
}

bool Window::confirmTwice(const std::wstring& keyName) {
    if (armedKey == keyName) { armedKey.clear(); return true; }
    armedKey = keyName;
    SetTimer(hwnd, TIMER_ARMED, 3000, nullptr);
    invalidate();
    return false;
}

void Window::toast(const std::wstring& message, bool error) {
    toastText = message;
    toastError = error;
    SetTimer(hwnd, TIMER_TOAST, error ? 7000 : 3000, nullptr);
    invalidate();
}

/* ================= Painting ================= */
void Window::paint() {
    PAINTSTRUCT ps;
    BeginPaint(hwnd, &ps);
    if (!ensureTarget()) { EndPaint(hwnd, &ps); return; }
    auto size = rt->GetSize();
    W = size.width;
    H = size.height;
    hits.clear();
    for (EditBox* e : { &pageEdit, &findEdit, &nameEdit, &passEdit, &markEdit }) e->used = false;
    rt->BeginDraw();
    rt->SetTransform(D2D1::Matrix3x2F::Identity());
    rt->Clear(ColorF(palette().back));

    // the pages go underneath, so the bars are drawn after them
    float top = barHeight();
    if (mode == Mode::Merge) paintMerge(top);
    else if (doc) {
        view = { sideWidth(), top, W, H };
        paintPages();
    } else paintEmpty();

    paintToolbar();
    if (mode == Mode::Edit && doc) {
        if (settings.side) paintSidebar(top);
        if (findOpen) paintFindBar(top);
    }
    if (signOpen) paintSignatures();
    if (passDone) paintPassword();
    paintToast();
    paintTip();

    HRESULT result = rt->EndDraw();
    for (EditBox* e : { &pageEdit, &findEdit, &nameEdit, &passEdit, &markEdit })
        if (!e->used && e->shown) {
            e->shown = false;
            if (GetFocus() == e->hwnd) SetFocus(hwnd);
            ShowWindow(e->hwnd, SW_HIDE);
        }
    for (EditBox* e : { &pageEdit, &findEdit, &nameEdit, &passEdit, &markEdit })
        if (e->used) RedrawWindow(e->hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    EndPaint(hwnd, &ps);
    if (result == D2DERR_RECREATE_TARGET) { dropTarget(); invalidate(); }
}

// the second row exists while editing, and needs two lines in narrow windows
float Window::barHeight() const {
    return mode == Mode::Edit && doc ? (W < 1180 ? 133.0f : 94.0f) : 53.0f;
}

void Window::paintToolbar() {
    const Palette& p = palette();
    float bottom = barHeight() - 1;
    Box all{ 0, 0, W, bottom };
    fill(all, p.bar);
    fill({ 0, bottom, W, bottom + 1 }, p.border);
    hit(all, nullptr, L"", IDC_ARROW);     // clicks on the bar do not reach the pages under it
    paintMainRow();
    if (mode == Mode::Edit && doc) paintSubRow(53);
}

void Window::paintMainRow() {
    float x = 12;
    const float y = 10, h = 32;
    auto add = [&](const std::wstring& text, int flags, std::function<void()> action, const std::wstring& tipText = L"", float pad = 22) {
        float w = std::max(34.0f, measure(text, 13) + pad);
        button(box(x, y, w, h), text, flags, std::move(action), tipText);
        x += w + 6;
    };
    add(L"Edit", mode == Mode::Edit ? ACTIVE : 0, [this] { setMode(Mode::Edit); }, L"", 28);
    x -= 6;
    add(L"Merge", mode == Mode::Merge ? ACTIVE : 0, [this] { setMode(Mode::Merge); }, L"", 28);
    x += 4;
    bool has = mode == Mode::Edit && doc;
    if (has) add(L"☰", settings.side ? ACTIVE : 0, [this] { toggleSide(); }, L"Sidebar: pages, contents, bookmarks");
    if (mode == Mode::Edit) add(L"Open PDF", 0, [this] { chooseAndOpen(); }, L"Open (Ctrl+O)");

    float right = W - 12;
    auto addRight = [&](const std::wstring& text, int flags, std::function<void()> action, const std::wstring& tipText) {
        float w = std::max(34.0f, measure(text, 13) + 22);
        button(box(right - w, y, w, h), text, flags, std::move(action), tipText);
        right -= w + 6;
    };
    if (has) addRight(L"Save PDF", PRIMARY, [this] { save(); }, L"Save a copy (Ctrl+S)");
    addRight(settings.dark ? L"☀ Light" : L"🌙 Dark", 0, [] {
        settings.dark = !settings.dark;
        saveSettings();
        for (auto w : all) w->themeChanged();
    }, L"Light or dark mode");
    if (!has) return;
    addRight(L"↷", redoStack.empty() ? DISABLED : 0, [this] { undo(true); }, L"Redo (Ctrl+Y)");
    addRight(L"↶", undoStack.empty() ? DISABLED : 0, [this] { undo(false); }, L"Undo (Ctrl+Z)");

    x += 4;
    static const wchar_t* names[] = { L"Select", L"Text", L"Draw", L"Highlight", L"Eraser" };
    static const wchar_t* tips[] = { L"Select and move (V)", L"Write text (T)", L"Draw (D)", L"Highlight (H)", L"Erase drawings (E)" };
    float widths[5], total = 6;
    for (int i = 0; i < 5; i++) total += (widths[i] = measure(names[i], 13) + 18) + 2;
    fill(box(x, y - 1, total, h + 2), settings.dark ? 0x0c0c0c : 0xf0f1f5, 9);
    float tx = x + 4;
    for (int i = 0; i < 5; i++) {
        button(box(tx, y + 2, widths[i], h - 4), names[i], FLAT | (tool == (Tool)i ? ACTIVE : 0), [this, i] { setTool((Tool)i); }, tips[i]);
        tx += widths[i] + 2;
    }
    x += total + 8;
    add(L"Image", 0, [this] { chooseImage(); }, L"Add an image");
    add(L"Signatures", 0, [this] { openSignatures(); }, L"Your saved signatures");
}

void Window::paintSubRow(float top) {
    const Palette& p = palette();
    fill({ 0, top - 1, W, top }, settings.dark ? 0x1f1f1f : 0xeef0f4);
    float y = top + 6;
    const float h = 28;
    Obj* o = byId(selected);
    Tool kind = tool;
    if (o) kind = o->kind == Kind::Text ? Tool::Text : o->kind == Kind::Draw ? (o->highlight ? Tool::Highlight : Tool::Draw) : Tool::Select;
    Style* defaults = kind == Tool::Text ? &settings.text : kind == Tool::Draw ? &settings.draw : kind == Tool::Highlight ? &settings.highlight : nullptr;
    Style now = defaults ? *defaults : Style{};
    if (o && o->kind != Kind::Image) now = { o->color, o->font, o->size, o->bold, o->width };

    float x = 14;
    auto text = [&](const std::wstring& s, uint32_t color) {
        float w = measure(s, 12);
        label(s, box(x, y, w + 2, h), color, Align::Left, 12);
        x += w + 7;
    };
    auto add = [&](const std::wstring& s, int flags, std::function<void()> action, const std::wstring& tipText, float w = 0) {
        if (!w) w = measure(s, 12) + 20;
        button(box(x, y + 2, w, h - 4), s, flags | SMALL, std::move(action), tipText);
        x += w + 5;
    };

    if (defaults) {
        text(L"Color", p.text);
        for (uint32_t color : SWATCHES) {
            D2D1_POINT_2F c{ x + 9, y + h / 2 };
            brush->SetColor(ColorF(color));
            rt->FillEllipse(D2D1::Ellipse(c, 8, 8), brush);
            bool on = now.color == color;
            brush->SetColor(ColorF(on ? (settings.dark ? 0xaaaaaa : p.accent) : p.border));
            rt->DrawEllipse(D2D1::Ellipse(c, 10, 10), brush, on ? 2.0f : 1.0f);
            hit(box(x - 1, y + 4, 21, 21), [this, color](Pt) {
                applyStyle([color](Style& s) { s.color = color; }, [color](Obj& q) { q.color = color; }, true);
            });
            x += 23;
        }
        Box custom = box(x + 2, y + 5, 26, h - 10);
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
        slider(box(x, y + 4, 110, h - 8), now.width, 1, 30, [this](float v, bool final) {
            v = std::round(v * 2) / 2;
            applyStyle([v](Style& s) { s.width = v; }, [v](Obj& q) { q.width = v; }, final);
        });
        x += 116;
        wchar_t s[16];
        swprintf_s(s, L"%g", now.width);
        text(s, p.muted);
    }
    if (o) {
        x += 4;
        add(L"Duplicate", 0, [this] { duplicate(); }, L"Duplicate (Ctrl+D)");
        add(L"Delete", DANGER, [this] { deleteSelected(); }, L"Delete (Del)");
    }
    float leftEnd = x;

    // right-hand side, laid out from the edge; it drops to a row of its own in narrow windows
    bool wrapped = W < 1180;
    float ry = wrapped ? top + 41 : y;
    float r = W - 12;
    auto addRight = [&](const std::wstring& s, int flags, std::function<void()> action, const std::wstring& tipText, float w = 0) {
        if (!w) w = measure(s, 12) + 18;
        button(box(r - w, ry + 2, w, h - 4), s, flags | SMALL, std::move(action), tipText);
        r -= w + 4;
    };
    addRight(armedKey == L"close" ? L"Discard edits?" : L"Close", armedKey == L"close" ? DANGER : 0, [this] {
        if (!dirty() || confirmTwice(L"close")) closeDocument();
    }, L"Close this document");
    r -= 6;
    addRight(L"+", 0, [this] { setZoom(zoom * 1.2f); }, L"Zoom in", 28);
    addRight(std::to_wstring((int)std::lround(zoom * 100)) + L"%", 0, [this] { setZoom(0, true); }, L"Fit to width", 56);
    addRight(L"−", 0, [this] { setZoom(zoom / 1.2f); }, L"Zoom out", 28);
    r -= 6;
    std::wstring total = L"/ " + std::to_wstring(doc->count());
    float tw = measure(total, 12) + 4;
    label(total, box(r - tw, ry, tw, h), p.muted, Align::Left, 12);
    r -= tw + 4;
    makeEdit(pageEdit, ES_CENTER | ES_NUMBER);
    if (GetFocus() != pageEdit.hwnd) {
        std::wstring shown = std::to_wstring(currentPage() + 1);
        if (textIn(pageEdit) != shown) SetWindowTextW(pageEdit.hwnd, shown.c_str());
    }
    if (!signOpen && !passDone) place(pageEdit, box(r - 48, ry + 2, 48, h - 4));
    r -= 54;
    label(L"Page", box(r - 34, ry, 34, h), p.muted, Align::Right, 12);
    r -= 44;
    if (settings.dark) addRight(L"Dark pages", settings.darkPages ? ACTIVE : 0, [] {
        settings.darkPages = !settings.darkPages;
        saveSettings();
        for (auto w : all) w->themeChanged();
    }, L"Darken the PDF pages too (turn off to see true colours)");
    addRight(L"Print", 0, [this] { print(); }, L"Print (Ctrl+P)");
    addRight(L"Find", findOpen ? ACTIVE : 0, [this] { findOpen ? closeFind() : openFind(); }, L"Find (Ctrl+F)");
    int page = currentPage();
    addRight(marked(page) ? L"★ Bookmarked" : L"☆ Bookmark", marked(page) ? ACTIVE : 0, [this] { toggleMark(currentPage()); },
             L"Bookmark this page (Ctrl+B)");
    float from = wrapped ? 14 : leftEnd + 10;
    if (r - from > 70) label(docName, { from, ry, r - 8, ry + h }, p.muted, Align::Right, 12);
}

void Window::paintToast() {
    if (toastText.empty()) return;
    float w = std::min(measure(toastText) + 36, W - 32);
    Box b = box((W - w) / 2, H - 62, w, 38);
    fill(b, toastError ? 0xb91c1c : settings.dark ? 0x1c1c1c : 0x1a1a2e, 9);
    label(toastText, { b.left + 12, b.top, b.right - 12, b.bottom }, settings.dark && !toastError ? 0xcccccc : 0xffffff);
}

void Window::paintTip() {
    if (!tipVisible || tip.empty() || drag) return;
    float w = measure(tip, 12) + 16;
    float x = clampTo((tipFor.left + tipFor.right - w) / 2, 4.0f, std::max(4.0f, W - w - 4));
    float y = tipFor.bottom + 6;
    if (y + 24 > H) y = tipFor.top - 30;
    Box b = box(x, y, w, 24);
    fill(b, settings.dark ? 0x1c1c1c : 0x1a1a2e, 5);
    label(tip, b, 0xf0f0f0, Align::Center, 12);
}

/* ================= Password ================= */
void Window::askPassword(const std::wstring& message, std::function<void(const std::string*)> done) {
    if (passDone) answerPassword(false);
    passPrompt = message;
    passDone = std::move(done);
    makeEdit(passEdit, ES_PASSWORD);
    SetWindowTextW(passEdit.hwnd, L"");
    invalidate();
    UpdateWindow(hwnd);
    SetFocus(passEdit.hwnd);
}

void Window::answerPassword(bool ok) {
    if (!passDone) return;
    auto done = std::move(passDone);
    passDone = nullptr;
    std::string typed = utf8(textIn(passEdit));
    SetWindowTextW(passEdit.hwnd, L"");
    SetFocus(hwnd);
    done(ok ? &typed : nullptr);
    invalidate();
}

void Window::paintPassword() {
    const Palette& p = palette();
    hits.clear();
    pageEdit.used = findEdit.used = nameEdit.used = markEdit.used = false;
    fill({ 0, 0, W, H }, 0x14142a, 0, 0.45f);
    Box d = box((W - 420) / 2, std::max(20.0f, (H - 170) / 2), 420, 170);
    fill(d, p.bar, 12);
    stroke(d, p.border, 12);
    label(L"Password", box(d.left + 20, d.top + 14, 380, 28), p.text, Align::Left, 17, true);
    label(passPrompt, box(d.left + 20, d.top + 50, 380, 24), p.text, Align::Left);
    place(passEdit, box(d.left + 20, d.top + 88, 380, 32));
    button(box(d.right - 96, d.top + 128, 76, 30), L"Open", PRIMARY, [this] { answerPassword(true); });
    button(box(d.right - 180, d.top + 128, 76, 30), L"Cancel", 0, [this] { answerPassword(false); });
}

void Window::loadWithPassword(std::shared_ptr<Bytes> bytes, const std::wstring& name, const std::string& password,
                              std::function<void(std::unique_ptr<Document>)> done, std::function<void()> failed) {
    bool need = false;
    std::wstring error;
    auto d = Document::open(*bytes, password, need, error);
    if (d) return done(std::move(d));
    if (need) {
        std::wstring message = password.empty() ? name + L" is password protected." : L"Wrong password, try again.";
        return askPassword(message, [this, bytes, name, done, failed](const std::string* typed) {
            if (!typed) { if (failed) failed(); return; }
            loadWithPassword(bytes, name, typed->empty() ? std::string(" ") : *typed, done, failed);
        });
    }
    toast(L"Could not open " + name + L": " + error, true);
    if (failed) failed();
}

/* ================= Input ================= */
void Window::mouseDown(Pt p) {
    mouse = p;
    tipVisible = false;
    KillTimer(hwnd, TIMER_TIP);
    SetFocus(hwnd);
    for (auto it = hits.rbegin(); it != hits.rend(); ++it)
        if (inside(it->r, p)) {
            auto down = it->down;      // the action may repaint and rebuild the list
            drag = {};
            SetCapture(hwnd);
            if (down) down(p);
            if (!drag && GetCapture() == hwnd) ReleaseCapture();
            break;
        }
    invalidate();
}

void Window::mouseMove(Pt p) {
    bool moved = p.x != mouse.x || p.y != mouse.y;
    mouse = p;
    if (!moved) return;
    if (drag) {
        auto move = drag.move;
        if (move) move(p);
        invalidate();
        return;
    }
    const Hit* over = nullptr;
    for (auto it = hits.rbegin(); it != hits.rend(); ++it)
        if (inside(it->r, p)) { over = &*it; break; }
    std::wstring next = over ? over->tip : L"";
    if (next != tip) {
        tip = next;
        tipVisible = false;
        if (over) tipFor = over->r;
        if (!tip.empty()) SetTimer(hwnd, TIMER_TIP, 600, nullptr);
        else KillTimer(hwnd, TIMER_TIP);
    }
    invalidate();
}

void Window::mouseUp(Pt p) {
    if (!drag) return;
    auto up = drag.up;
    drag = {};
    if (GetCapture() == hwnd) ReleaseCapture();
    if (up) up(p);
    invalidate();
}

void Window::wheel(float delta, bool horizontal, Pt p) {
    float amount = -delta / WHEEL_DELTA * 90;
    if (passDone) return;
    if (signOpen) signScroll = std::max(0.0f, signScroll + amount);
    else if (mode == Mode::Merge) mergeScroll = std::max(0.0f, mergeScroll + amount);
    else if (doc && GetKeyState(VK_CONTROL) < 0) setZoom(zoom * std::exp(delta / WHEEL_DELTA * 0.15f), false, &p);
    else if (doc && p.x < sideWidth() && p.y > view.top) sideScroll = clampTo(sideScroll + amount, 0.0f, std::max(0.0f, sideContent - (H - view.top - 36)));
    else if (doc) {
        if (horizontal || GetKeyState(VK_SHIFT) < 0) scrollBy(horizontal ? -amount : amount, 0);
        else scrollBy(0, amount);
    }
    tipVisible = false;
    if (drag && drag.move) drag.move(p);
    invalidate();
}

void Window::setMode(Mode m) {
    if (m == mode) return;
    finishEditing();
    finishRename(true);
    mode = m;
    if (mode == Mode::Edit && doc && fit) setZoom(0, true);
    SetFocus(hwnd);
    invalidate();
}

void Window::toggleFullscreen() {
    fullscreen = !fullscreen;
    DWORD style = GetWindowLongW(hwnd, GWL_STYLE);
    if (fullscreen) {
        MONITORINFO mi{ sizeof mi };
        placement.length = sizeof placement;
        if (!GetWindowPlacement(hwnd, &placement) || !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) return;
        SetWindowLongW(hwnd, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongW(hwnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(hwnd, &placement);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
}

bool Window::key(WPARAM vk) {
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    if (passDone) { if (vk == VK_ESCAPE) answerPassword(false); return true; }
    if (vk == VK_F11) { toggleFullscreen(); return true; }
    if (signOpen) {
        if (vk == VK_ESCAPE) closeSignatures();
        else if (ctrl && vk == 'V') pasteImage();
        return true;
    }
    if (ctrl && vk == 'W') { PostMessageW(hwnd, WM_CLOSE, 0, 0); return true; }
    if (ctrl && vk == 'N') { Window::create(false); return true; }
    if (ctrl && vk == 'O') { mode == Mode::Merge ? chooseMergeFiles() : chooseAndOpen(); return true; }
    if (mode != Mode::Edit || !doc) return false;
    if (editing) {
        editKey(vk);
        invalidate();
        return true;
    }
    if (ctrl) {
        if (vk == 'F') openFind();
        else if (vk == 'P') print();
        else if (vk == 'B') toggleMark(currentPage());
        else if (vk == 'S') save();
        else if (vk == 'Z') undo(shift);
        else if (vk == 'Y') undo(true);
        else if (vk == 'D') duplicate();
        else if (vk == 'C') copyText();
        else if (vk == 'V') pasteImage();
        else if (vk == VK_OEM_PLUS || vk == VK_ADD) setZoom(zoom * 1.2f);
        else if (vk == VK_OEM_MINUS || vk == VK_SUBTRACT) setZoom(zoom / 1.2f);
        else if (vk == '0' || vk == VK_NUMPAD0) setZoom(0, true);
        else if (vk == VK_HOME) goToPage(0);
        else if (vk == VK_END) goToPage(doc->count() - 1);
        else return false;
        invalidate();
        return true;
    }
    if (GetKeyState(VK_MENU) < 0) return false;
    float page = std::max(60.0f, heightOf(view) - 60);
    if (vk == VK_F3) findOpen ? stepFind(shift ? -1 : 1) : openFind();
    else if (vk == 'V') setTool(Tool::Select);
    else if (vk == 'T') setTool(Tool::Text);
    else if (vk == 'D') setTool(Tool::Draw);
    else if (vk == 'H') setTool(Tool::Highlight);
    else if (vk == 'E') setTool(Tool::Erase);
    else if (vk == VK_PRIOR) scrollBy(0, -page);
    else if (vk == VK_NEXT) scrollBy(0, page);
    else if (vk == VK_SPACE) scrollBy(0, shift ? -page : page);
    else if (Obj* o = byId(selected)) {
        float step = shift ? 10.0f : 1.0f;
        if (vk == VK_DELETE || vk == VK_BACK) deleteSelected();
        else if (vk == VK_ESCAPE) select(0);
        else if (vk == VK_RETURN && o->kind == Kind::Text) {
            startEditing(o->id);
        } else if (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN) {
            o->x += vk == VK_LEFT ? -step : vk == VK_RIGHT ? step : 0;
            o->y += vk == VK_UP ? -step : vk == VK_DOWN ? step : 0;
            commit();
        } else return false;
    } else {
        if (vk == VK_ESCAPE) { if (findOpen) closeFind(); selA = selB = {}; }
        else if (vk == VK_LEFT) goToPage(currentPage() - 1);
        else if (vk == VK_RIGHT) goToPage(currentPage() + 1);
        else if (vk == VK_UP) scrollBy(0, -60);
        else if (vk == VK_DOWN) scrollBy(0, 60);
        else if (vk == VK_HOME) goToPage(0);
        else if (vk == VK_END) goToPage(doc->count() - 1);
        else return false;
    }
    invalidate();
    return true;
}

void Window::character(wchar_t c) {
    if (!editing || passDone || signOpen) return;
    if (c == L'\r') editInsert(L"\n");
    else if (c == L'\t') editInsert(L"    ");
    else if (c >= 32 && c != 127) editInsert(std::wstring(1, c));
    invalidate();
}

LRESULT CALLBACK Window::proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    Window* self = reinterpret_cast<Window*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        self = static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        self->hwnd = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->scale = GetDpiForWindow(h) / 96.0f;
        self->editFont = CreateFontW(-(int)(13 * self->scale), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    }
    if (!self) return DefWindowProcW(h, msg, w, l);
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        all.erase(std::remove(all.begin(), all.end(), self), all.end());
        delete self;
        if (all.empty()) PostQuitMessage(0);
        return DefWindowProcW(h, msg, w, l);
    }
    return self->handle(msg, w, l);
}

LRESULT Window::handle(UINT msg, WPARAM w, LPARAM l) {
    auto point = [&](LPARAM at) { return Pt{ GET_X_LPARAM(at) / scale, GET_Y_LPARAM(at) / scale }; };
    switch (msg) {
    case WM_PAINT: paint(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE:
        if (w == SIZE_MINIMIZED) {
            // nothing is visible: give the memory back
            dropTarget();
            if (doc) doc->trim(0);
            SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
            return 0;
        }
        if (rt) rt->Resize(D2D1::SizeU(LOWORD(l), HIWORD(l)));
        W = LOWORD(l) / scale;
        H = HIWORD(l) / scale;
        if (doc) {
            view = { sideWidth(), view.top, W, H };
            if (fit && mode == Mode::Edit) setZoom(0, true);
            clampScroll();
        }
        if (w == SIZE_RESTORED && !fullscreen) {
            settings.winW = (int)(W + 16);
            settings.winH = (int)(H + 39);
        }
        invalidate();
        return 0;
    case WM_GETMINMAXINFO: {
        auto info = reinterpret_cast<MINMAXINFO*>(l);
        info->ptMinTrackSize = { (LONG)(940 * scale), (LONG)(560 * scale) };
        return 0;
    }
    case WM_DPICHANGED: {
        scale = HIWORD(w) / 96.0f;
        auto r = reinterpret_cast<RECT*>(l);
        dropTarget();
        DeleteObject(editFont);
        editFont = CreateFontW(-(int)(13 * scale), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        for (EditBox* e : { &pageEdit, &findEdit, &nameEdit, &passEdit, &markEdit })
            if (e->hwnd) { SendMessageW(e->hwnd, WM_SETFONT, (WPARAM)editFont, TRUE); e->shown = false; }
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_LBUTTONDOWN: mouseDown(point(l)); return 0;
    case WM_LBUTTONDBLCLK:
        mouseDown(point(l));
        if (!signOpen && !passDone && mode == Mode::Edit && doc && inside(view, point(l))) pageDouble(point(l));
        return 0;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT track{ sizeof track, TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&track);
        mouseMove(point(l));
        return 0;
    }
    case WM_MOUSELEAVE:
        if (!drag) { mouse = { -1, -1 }; tip.clear(); tipVisible = false; invalidate(); }
        return 0;
    case WM_LBUTTONUP: mouseUp(point(l)); return 0;
    case WM_CAPTURECHANGED:
        if ((HWND)l != hwnd && drag) { auto up = drag.up; drag = {}; if (up) up(mouse); invalidate(); }
        return 0;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        POINT at{ GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        ScreenToClient(hwnd, &at);
        wheel((float)GET_WHEEL_DELTA_WPARAM(w), msg == WM_MOUSEHWHEEL, { at.x / scale, at.y / scale });
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT) {
            LPCWSTR cursor = IDC_ARROW;
            for (auto it = hits.rbegin(); it != hits.rend(); ++it)
                if (inside(it->r, mouse)) { cursor = it->cursor; break; }
            // over the pages the cursor follows the tool and what is under it
            if (cursor == nullptr) {
                cursor = IDC_ARROW;
                if (tool == Tool::Text) cursor = IDC_IBEAM;
                else if (tool == Tool::Draw || tool == Tool::Highlight || tool == Tool::Erase) cursor = IDC_CROSS;
                else if (doc) {
                    int page = pageAt(mouse);
                    if (page >= 0) {
                        Pt q = toPage(page, mouse);
                        Obj* s = byId(selected);
                        int target;
                        std::string url;
                        if (s && s->page == page) {
                            Box b = objectBox(*s);
                            if (std::hypot(q.x - b.right, q.y - b.bottom) * zoom <= 11) cursor = IDC_SIZENWSE;
                        }
                        if (cursor == IDC_ARROW) {
                            if (objectAt(page, q)) cursor = IDC_SIZEALL;
                            else if (doc->linkAt(page, q.x, q.y, target, url)) cursor = IDC_HAND;
                            else if (doc->charAt(page, q.x, q.y, 3) >= 0) cursor = IDC_IBEAM;
                        }
                    }
                }
            }
            SetCursor(LoadCursorW(nullptr, cursor));
            return TRUE;
        }
        break;
    case WM_KEYDOWN: if (key(w)) return 0; break;
    case WM_CHAR: character((wchar_t)w); return 0;
    case WM_TIMER:
        KillTimer(hwnd, w);
        if (w == TIMER_TOAST) toastText.clear();
        else if (w == TIMER_ARMED) armedKey.clear();
        else if (w == TIMER_TIP) tipVisible = true;
        else if (w == TIMER_FIND) startSearch();
        else if (w == TIMER_SEARCH) searchMore();
        else if (w == TIMER_AUTOSAVE) autosave();
        invalidate();
        return 0;
    case WM_APP_RENDER: renderOne(); return 0;
    case WM_COMMAND: {
        HWND from = (HWND)l;
        if (HIWORD(w) == EN_CHANGE && from == findEdit.hwnd && textIn(findEdit) != query) {
            query = textIn(findEdit);
            SetTimer(hwnd, TIMER_FIND, 200, nullptr);
        }
        if (HIWORD(w) == EN_SETFOCUS && from == pageEdit.hwnd) PostMessageW(from, EM_SETSEL, 0, -1);
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        const Palette& p = palette();
        HDC dc = (HDC)w;
        SetTextColor(dc, RGB((p.text >> 16) & 255, (p.text >> 8) & 255, p.text & 255));
        SetBkColor(dc, RGB((p.field >> 16) & 255, (p.field >> 8) & 255, p.field & 255));
        return (LRESULT)editBrush;
    }
    case WM_DROPFILES: drop((HDROP)w); return 0;
    case WM_CLOSE:
        finishEditing();
        finishRename(true);
        if (dirty()) {
            focus();
            if (MessageBoxW(hwnd, L"Edits that have not been saved will be lost.\n\nClose without saving your changes?",
                            L"PDF Tools", MB_ICONWARNING | MB_OKCANCEL | MB_DEFBUTTON2) != IDOK) return 0;
        }
        dropSession();
        saveMergeList();
        saveSettings();
        closeDocument();
        DestroyWindow(hwnd);
        return 0;
    case WM_QUERYENDSESSION:
        // Windows is shutting down: keep the edits, they are offered again at the next start
        finishEditing();
        autosave();
        saveMergeList();
        saveSettings();
        return TRUE;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}
