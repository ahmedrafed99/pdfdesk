// The typewriter in the window: its buttons and keys, and turning the typed sheet into a PDF.
#include "app.h"
#include "typewriter.h"
#include <cmath>

// an A4 page and the typed text on it, in points
constexpr PageSize SHEET{ 595, 842 };
constexpr float MARGIN_X = 90, MARGIN_Y = 72, TEXT_SIZE = 14;

void Window::startTyping() {
    for (Window* w : all)
        if (w != this && w->mode == Mode::Type) { w->focus(); return; }
    setMode(Mode::Type);
}

// leaving on purpose: the next start is not at the typewriter
void Window::leaveTyping() {
    Typewriter& t = Typewriter::shared();
    t.active = false;
    t.letGo();
    t.drop();
    t.save();
}

void Window::paintTyping() {
    Typewriter& t = Typewriter::shared();
    if (t.paint(rt, W, H)) invalidate();        // the next frame, at the screen's own pace

    float x = W - 12;
    auto add = [&](const std::wstring& text, std::function<void()> action, const std::wstring& tipText) {
        float w = measure(text, 13) + 22;
        x -= w;
        button(box(x, 12, w, 30), text, 0, [this, action = std::move(action)] { action(); Typewriter::shared().save(); invalidate(); }, tipText);
        x -= 6;
    };
    bool armed = armedKey == L"sheet";
    add(armed ? L"Press again to discard" : L"New sheet", [this] {
        if (Typewriter::shared().empty() || confirmTwice(L"sheet")) Typewriter::shared().clear();
    }, L"Take out this sheet and start a new one");
    add(L"Save as PDF", [this] { saveTyped(); }, L"Ctrl+S");
    add(t.literata ? L"Font: Literata" : L"Font: typewriter", [] { auto& s = Typewriter::shared(); s.literata = !s.literata; }, L"");
    add(t.zoomed ? L"View: zoomed" : L"View: standard", [] { auto& s = Typewriter::shared(); s.zoomed = !s.zoomed; }, L"");
    add(t.ambient ? L"Light: ambient" : L"Light: focused", [] { auto& s = Typewriter::shared(); s.ambient = !s.ambient; }, L"");
    add(t.muted ? L"Sound: off" : L"Sound: on", [] { auto& s = Typewriter::shared(); s.muted = !s.muted; }, L"");
    button(box(12, 12, measure(L"← Back", 13) + 22, 30), L"← Back", 0, [this] { setMode(Mode::Home); }, L"Esc");
}

// true if the key was dealt with; characters arrive separately
bool Window::typingKey(WPARAM vk) {
    Typewriter& t = Typewriter::shared();
    bool ctrl = GetKeyState(VK_CONTROL) < 0;
    if (vk == VK_ESCAPE) {
        if (t.zoomed) { t.zoomed = false; t.save(); }
        else if (fullscreen) toggleFullscreen();
        else setMode(Mode::Home);
    } else if (ctrl && vk == 'S') saveTyped();
    else if (vk == VK_SHIFT) t.press(MapVirtualKeyW(VK_RSHIFT, 0) && GetKeyState(VK_RSHIFT) < 0 ? tw::KEY_SHIFT_RIGHT : tw::KEY_SHIFT);
    else if (vk == VK_CAPITAL) t.press(tw::KEY_CAPS);
    invalidate();
    return true;
}

void Window::typed(wchar_t c) {
    if (c != 8 && c != L'\r' && (c < 32 || c == 127)) return;
    Typewriter::shared().type(c);
    SetTimer(hwnd, TIMER_TYPED, 500, nullptr);
    invalidate();
}

// the sheet becomes a new, unsaved PDF whose text can still be edited before it is saved
void Window::saveTyped() {
    Typewriter& t = Typewriter::shared();
    if (t.empty()) return toast(L"Type something first", true);
    t.save();
    std::vector<tw::Line> lines = t.lines();
    const size_t perPage = (size_t)((SHEET.h - 2 * MARGIN_Y) / (TEXT_SIZE * LINE));
    const int pages = (int)((lines.size() + perPage - 1) / perPage);

    Bytes out;
    std::wstring error;
    bool need = false;
    std::unique_ptr<Document> d;
    if (blankPdf(pages, SHEET, out)) d = Document::open(std::move(out), "", need, error);
    if (!d) return toast(L"The PDF could not be made", true);

    Window* target = hasDocument() ? Window::create(false) : this;      // an open document is never replaced
    if (!target) return;
    const int font = t.literata ? 1 : 2;        // Serif or Mono, the nearest of the PDF fonts
    target->setDocument(std::move(d), L"", L"typed.pdf");
    for (int page = 0; page < pages; page++) {
        Obj o;
        o.id = target->nextId++;
        o.page = page;
        o.x = MARGIN_X;
        o.y = MARGIN_Y;
        o.font = font;
        o.size = TEXT_SIZE;
        for (size_t i = page * perPage; i < std::min(lines.size(), (page + 1) * perPage); i++) {
            std::wstring line = lines[i].text;
            while (!line.empty() && line.back() == L' ') line.pop_back();
            o.text += (i > page * perPage ? L"\n" : L"") + line;
        }
        if (o.text.find_first_not_of(L'\n') == std::wstring::npos) continue;
        textBox(o, o.w, o.h);
        target->objects.push_back(std::move(o));
    }
    target->committed = target->objects;
    target->neverSaved = true;
    target->changed();
    target->updateTitle();
}
