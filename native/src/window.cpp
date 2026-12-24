// The window frame: drawing helpers, password prompt and input routing.
#include "app.h"
#include "typewriter.h"
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <cmath>
#include <cwctype>

std::vector<Window*> Window::all;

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
        wc.lpszClassName = L"" APP_ID "Window";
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
    CreateWindowExW(0, L"" APP_ID "Window", L"" APP_NAME, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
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

static COLORREF colorRef(uint32_t c) { return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255); }

void Window::makeEditFont() {
    uiCollection();                         // makes the bundled fonts known to GDI as well
    HFONT old = editFont;
    editFont = CreateFontW(-(int)(13 * scale), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, UI_FONT);
    for (EditBox* e : { &pageEdit, &findEdit, &nameEdit, &passEdit, &markEdit, &afterEdit, &hexEdit })
        if (e->hwnd) { SendMessageW(e->hwnd, WM_SETFONT, (WPARAM)editFont, TRUE); e->shown = false; }
    if (old) DeleteObject(old);
}

void Window::themeChanged() {
    BOOL dark = palette().dark;
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    // the title bar takes the colour of the toolbar (Windows 11; ignored before that)
    COLORREF caption = colorRef(palette().bar), title = colorRef(palette().text);
    DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof caption);
    DwmSetWindowAttribute(hwnd, 36 /* DWMWA_TEXT_COLOR */, &title, sizeof title);
    makeEditFont();
    if (editBrush) DeleteObject(editBrush);
    editBrush = CreateSolidBrush(colorRef(palette().field));
    dropTiles();
    for (auto& a : assetBitmaps) release(a.second);
    assetBitmaps.clear();
    for (auto& t : thumbs) release(t.second);
    thumbs.clear();
    for (auto& c : covers) release(c.second);
    covers.clear();
    for (auto& i : items) release(i->thumb);
    preview.drop();
    InvalidateRect(hwnd, nullptr, TRUE);
    for (EditBox* e : { &pageEdit, &findEdit, &nameEdit, &passEdit, &markEdit, &afterEdit, &hexEdit })
        if (e->hwnd) InvalidateRect(e->hwnd, nullptr, TRUE);
}

/* ================= Device ================= */
bool Window::ensureTarget() {
    if (rt && accelerated == (mode == Mode::Type)) return true;
    dropTarget();
    RECT r;
    GetClientRect(hwnd, &r);
    // software rendering: keeps the graphics driver out of the process, which saves tens of megabytes.
    // The typewriter animates large pictures, which needs the graphics card
    accelerated = mode == Mode::Type;
    auto props = D2D1::RenderTargetProperties(accelerated ? D2D1_RENDER_TARGET_TYPE_DEFAULT : D2D1_RENDER_TARGET_TYPE_SOFTWARE);
    auto size = D2D1::SizeU(std::max(1L, r.right), std::max(1L, r.bottom));
    if (FAILED(d2dFactory()->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(hwnd, size), &rt))) return false;
    rt->SetDpi(96 * scale, 96 * scale);
    rt->CreateSolidColorBrush(ColorF(0), &brush);
    return true;
}

void Window::dropTarget() {
    if (mode == Mode::Type || accelerated) Typewriter::shared().drop();
    dropTiles();
    for (auto& a : assetBitmaps) release(a.second);
    assetBitmaps.clear();
    for (auto& t : thumbs) release(t.second);
    thumbs.clear();
    for (auto& c : covers) release(c.second);
    covers.clear();
    for (auto& i : items) release(i->thumb);
    preview.drop();
    for (auto& s : signatures) release(s.bitmap);
    release(signPreview);
    release(toothBrush);
    dropTypewriterShots();
    release(pencilLayer);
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

void Window::gradient(const Box& b, const std::vector<D2D1_GRADIENT_STOP>& stops, bool vertical) {
    Com<ID2D1GradientStopCollection> collection;
    Com<ID2D1LinearGradientBrush> shade;
    D2D1_POINT_2F from{ b.left, b.top }, to{ vertical ? b.left : b.right, vertical ? b.bottom : b.top };
    if (SUCCEEDED(rt->CreateGradientStopCollection(stops.data(), (UINT32)stops.size(), &collection))
        && SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(from, to), collection, &shade)))
        rt->FillRectangle(b, shade);
}

static IDWriteTextFormat* uiFormat(float size, bool bold) {
    static std::map<std::pair<int, bool>, IDWriteTextFormat*> cache;
    auto& f = cache[{ (int)(size * 10), bold }];
    if (!f) {
        IDWriteFontCollection* bundled = uiCollection();
        writeFactory()->CreateTextFormat(bundled ? UI_FONT : L"Segoe UI", bundled, bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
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

uint32_t Window::button(const Box& b, const std::wstring& text, int flags, std::function<void()> action, const std::wstring& tipText) {
    const Theme& p = palette();
    bool disabled = flags & DISABLED, solid = !disabled && (flags & (PRIMARY | ACTIVE)), hover = !disabled && !drag && inside(b, mouse);
    uint32_t back = solid ? (hover ? p.accentHover : p.accent) : hover ? p.hover : p.field;
    uint32_t ink = solid ? p.onAccent : p.text;
    if (hover && (flags & DANGER)) ink = 0xdc2626;
    if (disabled) ink = p.muted;
    if (!(flags & FLAT) || solid || hover) fill(b, back, 7);
    if (!(flags & FLAT) && !solid) stroke(b, hover ? ((flags & DANGER) ? 0xdc2626 : p.edge) : p.border, 7);
    label(text, { b.left + 2, b.top, b.right - 2, b.bottom - 1 }, ink, Align::Center, (flags & SMALL) ? 12.0f : 13.0f, solid);
    onClick(b, std::move(action), tipText, !disabled);
    return ink;
}

// acts when the press is released on the same spot
void Window::onClick(const Box& b, std::function<void()> action, const std::wstring& tipText, bool enabled) {
    hit(b, [this, b, action = std::move(action), enabled](Pt) {
        if (!enabled) return;
        drag.up = [b, action](Pt at) { if (inside(b, at)) action(); };
    }, tipText, enabled ? IDC_HAND : IDC_ARROW);
}

void Window::slider(const Box& b, float value, float lo, float hi, std::function<void(float, bool)> change, std::optional<uint32_t> ink) {
    float mid = (b.top + b.bottom) / 2, t = clampTo((value - lo) / (hi - lo), 0.0f, 1.0f);
    float x = b.left + 7 + t * (widthOf(b) - 14);
    uint32_t on = ink.value_or(palette().on);
    fill({ b.left, mid - 2, b.right, mid + 2 }, ink.value_or(palette().border), 2, ink ? .22f : 1.0f);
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
    fill(t, palette().thumb, 4, inside(track, mouse) ? 0.9f : 0.65f);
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
            if (w == VK_RETURN) {
                int page = _wtoi(self->textIn(self->pageEdit).c_str()) - 1;
                if (self->mode == Mode::Merge) self->goToPreviewPage(page);
                else self->goToPage(page);
                SetFocus(self->hwnd);
                return 0;
            }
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
        } else if (h == self->hexEdit.hwnd) {
            if (w == VK_RETURN) { self->typedHex(); self->addMixedColor(); SetFocus(self->hwnd); return 0; }
            if (w == VK_ESCAPE) { self->closePicker(); SetFocus(self->hwnd); return 0; }
        } else if (h == self->afterEdit.hwnd) {
            if (w == VK_RETURN || w == VK_ESCAPE) { SetFocus(self->hwnd); self->invalidate(); return 0; }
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
    // an edit control writes from its top edge: give it exactly one line of its font, centred in the field
    TEXTMETRICW metrics{};
    HDC dc = GetDC(e.hwnd);
    HGDIOBJ before = SelectObject(dc, editFont);
    GetTextMetricsW(dc, &metrics);
    SelectObject(dc, before);
    ReleaseDC(e.hwnd, dc);
    LONG line = std::min<LONG>(metrics.tmHeight, (LONG)((heightOf(b) - 2) * scale));
    LONG top = (LONG)std::lround((b.top + b.bottom) / 2 * scale - line / 2.0f);
    RECT r{ (LONG)((b.left + 7) * scale), top, (LONG)((b.right - 7) * scale), top + line };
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
    for (EditBox* e : { &pageEdit, &findEdit, &nameEdit, &passEdit, &markEdit, &afterEdit, &hexEdit }) e->used = false;
    rt->BeginDraw();
    rt->SetTransform(D2D1::Matrix3x2F::Identity());
    rt->Clear(ColorF(palette().back));

    // the pages go underneath, so the bars are drawn after them
    if (mode == Mode::Type) paintTyping();
    else if (mode == Mode::Merge) paintMerge(BAR);
    else if (viewing()) {
        view = viewArea();
        paintPages();
        watchPlace();
    } else paintHome();

    if (mode != Mode::Type) paintToolbar();
    if (viewing()) {
        paintToolRail();
        paintNavRail();
        if (settings.side) paintSidebar(BAR);
        paintSelectionBar();
        if (findOpen) paintFindBar(BAR);
        paintStyleBar();
    }
    paintPicker();
    paintMenu();
    paintLooks();
    paintTypewriterPicker();
    if (mode == Mode::Merge) paintEnlarged();
    if (signOpen) paintSignatures();
    if (passDone) paintPassword();
    paintToast();
    paintTip();

    HRESULT result = rt->EndDraw();
    for (EditBox* e : { &pageEdit, &findEdit, &nameEdit, &passEdit, &markEdit, &afterEdit, &hexEdit })
        if (!e->used && e->shown) {
            e->shown = false;
            if (GetFocus() == e->hwnd) SetFocus(hwnd);
            ShowWindow(e->hwnd, SW_HIDE);
        }
    for (EditBox* e : { &pageEdit, &findEdit, &nameEdit, &passEdit, &markEdit, &afterEdit, &hexEdit })
        if (e->used) RedrawWindow(e->hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    EndPaint(hwnd, &ps);
    if (result == D2DERR_RECREATE_TARGET) { dropTarget(); invalidate(); }
}

void Window::paintToast() {
    if (toastText.empty()) return;
    float w = std::min(measure(toastText) + 36, W - 32);
    Box b = box((W - w) / 2, H - (mode == Mode::Type ? 128.0f : 62.0f), w, 38);    // clear of the dock
    fill(b, toastError ? 0xb91c1c : palette().toast, 9);
    label(toastText, { b.left + 12, b.top, b.right - 12, b.bottom }, toastError ? 0xffffff : palette().toastInk);
}

void Window::paintTip() {
    if (!tipVisible || tip.empty() || drag) return;
    float w = measure(tip, 12) + 16;
    float x = clampTo((tipFor.left + tipFor.right - w) / 2, 4.0f, std::max(4.0f, W - w - 4));
    float y = tipFor.bottom + 6;
    if (y + 24 > H || (mode == Mode::Type && tipFor.top > H / 2)) y = tipFor.top - 30;
    // the tips of the rails open sideways, so they do not cover the next button
    bool leftRail = tipFor.right <= RAIL, rightRail = tipFor.left >= W - RAIL;
    if (doc && mode == Mode::View && tipFor.top >= BAR && (leftRail || rightRail)) {
        x = leftRail ? RAIL + 6 : W - RAIL - w - 6;
        y = (tipFor.top + tipFor.bottom) / 2 - 12;
    }
    Box b = box(x, y, w, 24);
    fill(b, palette().toast, 5);
    label(tip, b, palette().toastInk, Align::Center, 12);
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
    const Theme& p = palette();
    hits.clear();
    pageEdit.used = findEdit.used = nameEdit.used = markEdit.used = afterEdit.used = hexEdit.used = false;
    fill({ 0, 0, W, H }, p.scrim, 0, 0.45f);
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
void Window::countClick(Pt p) {
    DWORD now = (DWORD)GetMessageTime();
    bool again = clicks && now - clickTime <= GetDoubleClickTime()
        && std::abs(p.x - clickAt.x) * scale <= GetSystemMetrics(SM_CXDOUBLECLK)
        && std::abs(p.y - clickAt.y) * scale <= GetSystemMetrics(SM_CYDOUBLECLK);
    clicks = again ? std::min(clicks + 1, 3) : 1;
    clickTime = now;
    clickAt = p;
}

void Window::mouseDown(Pt p) {
    countClick(p);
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
    if (quietSince > 0) { quietSince = 0; invalidate(); }
    if (!drag) reachFresh(p);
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
    menuOpen = looksOpen = false;
    picker = {};
    if (signOpen) signScroll = std::max(0.0f, signScroll + amount);
    else if (mode == Mode::Merge) {
        if (preview.enlarged >= 0) return;
        float& scroll = preview.doc && p.x >= preview.pane.left ? preview.scroll : mergeScroll;
        scroll = std::max(0.0f, scroll + amount);
    }
    else if (mode == Mode::Type) return;
    else if (!viewing()) homeScroll = std::max(0.0f, homeScroll + amount);
    else if (doc && GetKeyState(VK_CONTROL) < 0) setZoom(zoom * std::exp(delta / WHEEL_DELTA * 0.15f), false, &p);
    else if (doc && p.x >= view.right && p.x < W - RAIL && p.y > view.top) sideScroll = clampTo(sideScroll + amount, 0.0f, std::max(0.0f, sideContent - (H - view.top - 36)));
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
    if (m == Mode::Merge && doc) startMergeFromDocument();
    homeScroll = 0;
    quietSince = 0;
    if (mode == Mode::Type) leaveTyping();
    mode = m;
    if (mode == Mode::Type) { Typewriter::shared().active = true; Typewriter::shared().save(); }
    if (mode != Mode::Merge) closePreview();     // gives its memory back
    selected = 0;
    stroking = {};
    menuOpen = false;
    typewriterPicker = false;
    picker = {};
    if (viewing()) {
        view = viewArea();
        if (fit) setZoom(0, true);
        clampScroll();
    }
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
    if (typewriterPicker) {
        if (vk == VK_ESCAPE) { typewriterPicker = false; invalidate(); }
        return true;
    }
    if (picker.open && vk == VK_ESCAPE) { closePicker(); return true; }
    if (looksOpen && vk == VK_ESCAPE) { looksOpen = false; invalidate(); return true; }
    if (ctrl && vk == 'W') { PostMessageW(hwnd, WM_CLOSE, 0, 0); return true; }
    if (ctrl && vk == 'N') { Window::create(false); return true; }
    if (ctrl && vk == 'O') { mode == Mode::Merge ? chooseMergeFiles() : chooseAndOpen(); return true; }
    if (mode == Mode::Type) return typingKey(vk);
    if (mode == Mode::Merge && vk == VK_ESCAPE) {
        if (preview.enlarged >= 0) { preview.enlarged = -1; invalidate(); }
        else setMode(Mode::View);
        return true;
    }
    // Esc closes whatever is open first, and leaves full screen when there is nothing else
    if (fullscreen && vk == VK_ESCAPE && !menuOpen && !findOpen && !editing && !selected && tool == Tool::Select && !hasTextSelection()) {
        toggleFullscreen();
        return true;
    }
    if (mode == Mode::Home && doc && vk == VK_ESCAPE) { setMode(Mode::View); return true; }
    if (!viewing()) return false;
    if (menuOpen && vk == VK_ESCAPE) { menuOpen = false; invalidate(); return true; }
    if (editing) {
        editKey(vk);
        invalidate();
        return true;
    }
    if (ctrl) {
        if (vk == 'F') openFind();
        else if (vk == 'P') print();
        else if (vk == 'B') toggleMark(currentPage());
        else if (vk == 'S') save(shift);
        else if (vk == 'Z') undo(shift);
        else if (vk == 'Y') undo(true);
        else if (vk == 'D') duplicate();
        else if (vk == 'C') copyText();
        else if (vk == 'A') {
            // the drawing tools keep no text selection
            setTool(Tool::Select);
            select(0);
            selectAll();
        }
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
    else if (vk == 'H') toggleMarking();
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
        if (vk == VK_ESCAPE) { if (findOpen) closeFind(); else setTool(Tool::Select); selA = selB = {}; }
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
    if (passDone || signOpen || typewriterPicker) return;
    if (mode == Mode::Type) return typed(c);
    if (!editing) return;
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
        self->makeEditFont();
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
            view = viewArea();
            if (fit && mode != Mode::Merge) setZoom(0, true);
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
        makeEditFont();
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_LBUTTONDOWN: mouseDown(point(l)); return 0;
    case WM_LBUTTONDBLCLK:
        mouseDown(point(l));
        if (!signOpen && !passDone && mode == Mode::View && doc && inside(view, point(l))) pageDouble(point(l));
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
    case WM_RBUTTONUP:
        if (!signOpen && !passDone && viewing()) {
            // a right click puts the highlighter down; otherwise it brings the choices for selected text
            if (tool != Tool::Highlight) showSelectionBarAt(point(l));
            else if (!drag) {
                setTool(Tool::Select);
                select(0);
                selA = selB = {};
            }
        }
        return 0;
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
                if (tool == Tool::Draw) {
                    SetCursor(toolCursor(Icon::Draw, scale));
                    return TRUE;
                }
                // the highlighter points like the select tool: a text cursor over words
                else if (tool == Tool::Highlight && doc) {
                    int page = pageAt(mouse);
                    if (page >= 0 && overText(page, toPage(page, mouse))) cursor = IDC_IBEAM;
                }
                else if (tool == Tool::Text) cursor = IDC_IBEAM;
                else if (tool != Tool::Select) cursor = IDC_CROSS;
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
                            Obj* under = byId(objectAt(page, q));
                            // a highlight over text leaves the text selectable
                            if (under && !(under->highlight && overText(page, q))) cursor = IDC_SIZEALL;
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
    case WM_KEYUP:
    case WM_KILLFOCUS:
        if (mode == Mode::Type) { Typewriter::shared().letGo(); invalidate(); }
        break;
    case WM_TIMER:
        KillTimer(hwnd, w);
        if (w == TIMER_TYPED) Typewriter::shared().save();
        else if (w == TIMER_TOAST) toastText.clear();
        else if (w == TIMER_ARMED) armedKey.clear();
        else if (w == TIMER_TIP) tipVisible = true;
        else if (w == TIMER_FIND) startSearch();
        else if (w == TIMER_SEARCH) searchMore();
        else if (w == TIMER_AUTOSAVE) autosave();
        else if (w == TIMER_PLACE) savePlace(markKey);
        else if (w == TIMER_PREVIEW) { if (mode == Mode::Merge) buildPreview(); }
        invalidate();
        return 0;
    case WM_APP_RENDER: renderOne(); return 0;
    case WM_APP_FETCH: invalidate(); return 0;
    case WM_COMMAND: {
        HWND from = (HWND)l;
        if (HIWORD(w) == EN_CHANGE && from == findEdit.hwnd && textIn(findEdit) != query) {
            query = textIn(findEdit);
            SetTimer(hwnd, TIMER_FIND, 200, nullptr);
        }
        if (HIWORD(w) == EN_SETFOCUS && (from == pageEdit.hwnd || from == afterEdit.hwnd)) PostMessageW(from, EM_SETSEL, 0, -1);
        if (HIWORD(w) == EN_CHANGE && from == hexEdit.hwnd && GetFocus() == from) typedHex();
        if (HIWORD(w) == EN_SETFOCUS && from == afterEdit.hwnd) { insertWhere = 2; invalidate(); }
        if (HIWORD(w) == EN_CHANGE && from == afterEdit.hwnd && GetFocus() == from) {
            afterPage = _wtoi(textIn(afterEdit).c_str());
            if (doc) afterPage = clampTo(afterPage, 1, doc->count());
            mergeState = 0;
            mergeStatus.clear();
        }
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        const Theme& p = palette();
        HDC dc = (HDC)w;
        SetTextColor(dc, RGB((p.text >> 16) & 255, (p.text >> 8) & 255, p.text & 255));
        SetBkColor(dc, RGB((p.field >> 16) & 255, (p.field >> 8) & 255, p.field & 255));
        return (LRESULT)editBrush;
    }
    case WM_DROPFILES: drop((HDROP)w); return 0;
    case WM_CLOSE:
        if (mode == Mode::Type) Typewriter::shared().save();    // the next start is at the typewriter again
        finishEditing();
        finishRename(true);
        if (dirty()) {
            focus();
            if (MessageBoxW(hwnd, L"Edits that have not been saved will be lost.\n\nClose without saving your changes?",
                            L"" APP_NAME, MB_ICONWARNING | MB_OKCANCEL | MB_DEFBUTTON2) != IDOK) return 0;
        }
        dropSession();
        saveMergeList();
        saveSettings();
        if (doc && !docPath.empty()) rememberLast(docPath);     // with several windows, the last one closed wins
        closeDocument();
        DestroyWindow(hwnd);
        return 0;
    case WM_QUERYENDSESSION:
        // Windows is shutting down: keep the edits, they are offered again at the next start
        finishEditing();
        autosave();
        savePlace(markKey);
        saveMergeList();
        saveSettings();
        return TRUE;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}
