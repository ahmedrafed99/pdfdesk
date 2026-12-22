// The colour picker: a grid of greys, hues and their shades, your own colours behind "+", and a mixer to add them.
#include "app.h"
#include <cmath>

constexpr int COLUMNS = 10, SHADE_ROWS = 6, MAX_CUSTOM = 9;
constexpr float CELL = 22, STEP = 28, PAD = 12, INNER = COLUMNS * STEP - (STEP - CELL), WIDTH = INNER + 2 * PAD;
constexpr float MIX_FIELD = 150, MIX_HUE = 16;

static const uint32_t GREYS[COLUMNS] = { 0xffffff, 0xdbdbdb, 0xb8b8b8, 0x9c9c9c, 0x808080, 0x636363, 0x4a4a4a, 0x2e2e2e, 0x111111, 0x000000 };
static const uint32_t HUES[COLUMNS] = { 0xf23645, 0xff9800, 0xffeb3b, 0x4caf50, 0x089981, 0x00bcd4, 0x2962ff, 0x673ab7, 0x9c27b0, 0xe91e63 };
// each row of shades: what the hue is mixed with, and how far (of 255)
static const struct { uint32_t with; int by; } SHADES[SHADE_ROWS] = {
    { 0xffffff, 192 }, { 0xffffff, 140 }, { 0xffffff, 90 }, { 0xffffff, 40 }, { 0x000000, 70 }, { 0x000000, 130 },
};

/* ---------- colour arithmetic ---------- */
static uint32_t fromHsv(float h, float s, float v) {
    auto part = [&](float n) {
        float k = std::fmod(n + h / 60, 6.0f);
        return (uint32_t)std::lround((v - v * s * clampTo(std::min(k, 4 - k), 0.0f, 1.0f)) * 255);
    };
    return (part(5) << 16) | (part(3) << 8) | part(1);
}

static void toHsv(uint32_t color, float& h, float& s, float& v) {
    float r = ((color >> 16) & 255) / 255.0f, g = ((color >> 8) & 255) / 255.0f, b = (color & 255) / 255.0f;
    float hi = std::max({ r, g, b }), d = hi - std::min({ r, g, b });
    v = hi;
    s = hi ? d / hi : 0;
    if (!d) return;                         // a grey keeps the hue it had
    h = 60 * (hi == r ? (g - b) / d : hi == g ? (b - r) / d + 2 : (r - g) / d + 4);
    if (h < 0) h += 360;
}

static std::wstring hexOf(uint32_t color) {
    wchar_t s[8];
    swprintf_s(s, L"#%06X", color);
    return s;
}

/* ---------- own colours, kept across restarts ---------- */
static std::wstring colorsFile() { return dataDir() + L"\\colors.txt"; }

static std::vector<uint32_t>& customColors() {
    static std::vector<uint32_t> colors = [] {
        std::vector<uint32_t> out;
        Bytes data;
        if (readFile(colorsFile(), data)) {
            std::string all(data.begin(), data.end());
            for (size_t from = 0; from + 6 <= all.size() && out.size() < MAX_CUSTOM; from += 7)
                out.push_back(std::strtoul(all.substr(from, 6).c_str(), nullptr, 16) & 0xffffff);
        }
        return out;
    }();
    return colors;
}

static bool addCustomColor(uint32_t color) {
    auto& colors = customColors();
    std::erase(colors, color);
    colors.insert(colors.begin(), color);
    if (colors.size() > MAX_CUSTOM) colors.resize(MAX_CUSTOM);
    std::string all;
    for (uint32_t c : colors) {
        char line[8];
        sprintf_s(line, "%06x\n", c);
        all += line;
    }
    return writeFileSafe(colorsFile(), all.data(), all.size());
}

/* ---------- the panel ---------- */
void Window::openPicker(Pt at, uint32_t current, std::function<void(uint32_t)> apply) {
    picker = { true, false, at, current, std::move(apply) };
    invalidate();
}

void Window::closePicker() {
    picker = {};
    invalidate();
}

void Window::pickColor(uint32_t color) {
    auto apply = std::move(picker.apply);
    closePicker();
    if (apply) apply(color);
}

void Window::addMixedColor() {
    uint32_t color = fromHsv(picker.h, picker.s, picker.v);
    if (!addCustomColor(color)) toast(L"Could not save the colour", true);
    pickColor(color);
}

// what is typed into the hex box moves the mixer with it
void Window::typedHex() {
    std::wstring s = textIn(hexEdit);
    if (!s.empty() && s[0] == L'#') s.erase(0, 1);
    if (s.size() != 6 || s.find_first_not_of(L"0123456789abcdefABCDEF") != std::wstring::npos) return;
    toHsv(wcstoul(s.c_str(), nullptr, 16), picker.h, picker.s, picker.v);
    invalidate();
}

void Window::paintPicker() {
    if (!picker.open) return;
    const Theme& p = palette();
    const float height = picker.mixing ? PAD + MIX_FIELD + 10 + MIX_HUE + 10 + 30 + PAD
                                       : PAD + 2 * STEP + 8 + SHADE_ROWS * STEP + 9 + CELL + PAD;
    hit({ 0, 0, W, H }, [this](Pt) { closePicker(); }, L"", IDC_ARROW);
    Box panel = box(clampTo(picker.at.x, 6.0f, W - WIDTH - 6), clampTo(picker.at.y, BAR + 4, std::max(BAR + 4, H - height - 6)), WIDTH, height);
    fill(panel, p.bar, 12);
    stroke(panel, p.border, 12);
    hit(panel, nullptr, L"", IDC_ARROW);
    const float left = panel.left + PAD;
    float y = panel.top + PAD;

    if (!picker.mixing) {
        auto cell = [&](float x, float top, uint32_t color) {
            Box b = box(x, top, CELL, CELL);
            fill(b, color, 4);
            stroke(b, p.border, 4);
            if (color == picker.current) stroke({ b.left - 2.5f, b.top - 2.5f, b.right + 2.5f, b.bottom + 2.5f }, p.text, 6, 1.5f);
            else if (inside(b, mouse)) stroke({ b.left - 2, b.top - 2, b.right + 2, b.bottom + 2 }, p.muted, 6);
            hit(b, [this, color](Pt) { pickColor(color); });
        };
        for (int i = 0; i < COLUMNS; i++) {
            cell(left + i * STEP, y, GREYS[i]);
            cell(left + i * STEP, y + STEP, HUES[i]);
        }
        y += 2 * STEP + 8;
        for (const auto& shade : SHADES) {
            for (int i = 0; i < COLUMNS; i++) cell(left + i * STEP, y, blend(HUES[i], shade.with, shade.by));
            y += STEP;
        }
        fill(box(left, y + 1, INNER, 1), p.border);
        y += 9;
        const auto& own = customColors();
        for (size_t i = 0; i < own.size(); i++) cell(left + i * STEP, y, own[i]);
        iconButton(box(left + own.size() * STEP, y, CELL, CELL), Icon::Plus, FLAT, [this] {
            picker.mixing = true;
            toHsv(picker.current, picker.h, picker.s, picker.v);
            makeEdit(hexEdit, 0);
            SetWindowTextW(hexEdit.hwnd, hexOf(picker.current).c_str());
        }, L"Add a colour");
        return;
    }

    const uint32_t mixed = fromHsv(picker.h, picker.s, picker.v);
    // dragging anywhere in the field or along the strip keeps following the pointer
    auto follow = [this](const Box& b, std::function<void(float, float)> set) {
        hit(b, [this, b, set](Pt at) {
            auto move = [this, b, set](Pt q) {
                set(clampTo((q.x - b.left) / widthOf(b), 0.0f, 1.0f), clampTo((q.y - b.top) / heightOf(b), 0.0f, 1.0f));
                SetWindowTextW(hexEdit.hwnd, hexOf(fromHsv(picker.h, picker.s, picker.v)).c_str());
            };
            move(at);
            drag.move = move;
            drag.up = [](Pt) {};
        }, L"", IDC_CROSS);
    };
    auto knob = [&](float x, float top, uint32_t color) {
        brush->SetColor(ColorF(color));
        rt->FillEllipse(D2D1::Ellipse({ x, top }, 7, 7), brush);
        brush->SetColor(ColorF(0xffffff));
        rt->DrawEllipse(D2D1::Ellipse({ x, top }, 7, 7), brush, 2);
    };

    Box field = box(left, y, INNER, MIX_FIELD);
    fill(field, fromHsv(picker.h, 1, 1));
    gradient(field, { { 0, ColorF(0xffffff, 1) }, { 1, ColorF(0xffffff, 0) } }, false);
    gradient(field, { { 0, ColorF(0x000000, 0) }, { 1, ColorF(0x000000, 1) } }, true);
    follow(field, [this](float x, float top) { picker.s = x; picker.v = 1 - top; });
    knob(field.left + picker.s * INNER, field.top + (1 - picker.v) * MIX_FIELD, mixed);
    y += MIX_FIELD + 10;

    Box strip = box(left, y, INNER, MIX_HUE);
    std::vector<D2D1_GRADIENT_STOP> stops;
    for (int i = 0; i <= 6; i++) stops.push_back({ i / 6.0f, ColorF(fromHsv(i * 60.0f, 1, 1)) });
    gradient(strip, stops, false);
    follow(strip, [this](float x, float) { picker.h = x * 359.9f; });
    knob(strip.left + picker.h / 360 * INNER, strip.top + MIX_HUE / 2, fromHsv(picker.h, 1, 1));
    y += MIX_HUE + 10;

    Box chip = box(left, y, 30, 30);
    fill(chip, mixed, 6);
    stroke(chip, p.border, 6);
    place(hexEdit, box(left + 40, y, 100, 30));
    button(box(panel.right - PAD - 70, y, 70, 30), L"Add", PRIMARY, [this] { addMixedColor(); });
}
