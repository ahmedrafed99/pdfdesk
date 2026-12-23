// The typewriter's controls: a way back at the top left and a small dock under the machine. They fade
// away while typing and return when the mouse moves.
#include "app.h"
#include "typewriter.h"

namespace {

// the dock lies on a dark picture whatever the theme, so it has colours of its own
constexpr uint32_t GLASS = 0x121110, ON_GLASS = 0xe6ddc9, PAPER = 0xe9e1cf, PAPER_HOVER = 0xfff8e6, PAPER_INK = 0x201c16, WARN = 0xf87171;
constexpr float BUTTON = 40, PAD = 5, BETWEEN = 4, RULE = 13;
constexpr double FADE_MS = 350;

}

void Window::paintTypingControls() {
    Typewriter& t = Typewriter::shared();
    float alpha = 1;
    if (quietSince > 0) {
        alpha = (float)std::max(0.0, 1 - (tw::now() - quietSince) / FADE_MS);
        if (alpha <= 0) return;         // gone, and nothing to press
        invalidate();
    }
    rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                        D2D1::IdentityMatrix(), alpha), nullptr);

    auto glass = [&](const Box& b) {
        fill(b, GLASS, 14, .86f);
        brush->SetColor(ColorF(0xffffff, .09f));
        rt->DrawRoundedRectangle(D2D1::RoundedRect(b, 14, 14), brush);
        hit(b, nullptr, L"", IDC_ARROW);
    };
    auto press = [this](const Box& b, std::function<void()> action, const std::wstring& tipText) {
        if (inside(b, mouse)) fill(b, 0xffffff, 10, .11f);
        onClick(b, [this, action = std::move(action)] { action(); Typewriter::shared().save(); invalidate(); }, tipText);
    };

    const Box back = box(14, 14, BUTTON + 2 * PAD, BUTTON + 2 * PAD);
    glass(back);
    const Box arrow = box(back.left + PAD, back.top + PAD, BUTTON, BUTTON);
    press(arrow, [this] { setMode(Mode::Home); }, L"Back (Esc)");
    paintIcon(Icon::Back, arrow, ON_GLASS);

    struct Item { Icon icon; std::wstring tip; std::function<void()> action; };
    std::vector<Item> items = {
        { Icon::Swap, L"Change typewriter", [this] { chooseTypewriter(); } },
        { Icon::Font, t.literata ? L"Font: Literata" : L"Font: typewriter", [] { auto& s = Typewriter::shared(); s.literata = !s.literata; } },
    };
    if (t.showsClassic()) {
        items.push_back({ Icon::Zoom, t.zoomed ? L"View: zoomed" : L"View: standard", [] { auto& s = Typewriter::shared(); s.zoomed = !s.zoomed; } });
        items.push_back({ Icon::Light, t.ambient ? L"Light: ambient" : L"Light: focused", [] { auto& s = Typewriter::shared(); s.ambient = !s.ambient; } });
    }
    items.push_back({ t.muted ? Icon::Muted : Icon::Sound, t.muted ? L"Sound: off" : L"Sound: on", [] { auto& s = Typewriter::shared(); s.muted = !s.muted; } });

    // discarding asks again, in words, where the button was
    const bool armed = armedKey == L"sheet";
    const float discardW = armed ? measure(L"Discard?", 13, true) + 24 : BUTTON;
    const float saveW = measure(L"Save as PDF", 13, true) + 52;
    const float width = 2 * PAD + items.size() * (BUTTON + BETWEEN) + discardW + RULE + saveW;
    const Box dock = box(std::floor((W - width) / 2), H - 22 - BUTTON - 2 * PAD, width, BUTTON + 2 * PAD);
    glass(dock);

    float x = dock.left + PAD;
    const float y = dock.top + PAD;
    for (Item& item : items) {
        const Box b = box(x, y, BUTTON, BUTTON);
        press(b, std::move(item.action), item.tip);
        paintIcon(item.icon, b, ON_GLASS);
        x += BUTTON + BETWEEN;
    }
    const Box sheet = box(x, y, discardW, BUTTON);
    press(sheet, [this] {
        if (Typewriter::shared().empty() || confirmTwice(L"sheet")) Typewriter::shared().clear();
    }, armed ? L"Press again to discard this sheet" : L"New sheet");
    if (armed) label(L"Discard?", sheet, WARN, Align::Center, 13, true);
    else paintIcon(Icon::NewSheet, sheet, ON_GLASS);
    x += discardW;
    fill(box(x + RULE / 2, y + 6, 1, BUTTON - 12), 0xffffff, 0, .13f);
    x += RULE;

    const Box save = box(x, y, saveW, BUTTON);
    fill(save, inside(save, mouse) ? PAPER_HOVER : PAPER, 10);
    paintIcon(Icon::Save, box(save.left + 10, y, 22, BUTTON), PAPER_INK);
    label(L"Save as PDF", { save.left + 36, save.top, save.right - 8, save.bottom }, PAPER_INK, Align::Left, 13, true);
    onClick(save, [this] { saveTyped(); }, L"Ctrl+S");

    rt->PopLayer();
}
