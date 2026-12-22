// The slim bar beside the tool rail: colour and size of the current tool or of the selected object.
#include "app.h"
#include <cmath>

void Window::swatch(Pt centre, uint32_t color, bool on, std::function<void()> action) {
    const Theme& p = palette();
    D2D1_POINT_2F c{ centre.x, centre.y };
    brush->SetColor(ColorF(color));
    rt->FillEllipse(D2D1::Ellipse(c, 8, 8), brush);
    brush->SetColor(ColorF(on ? p.on : p.border));
    rt->DrawEllipse(D2D1::Ellipse(c, 10, 10), brush, on ? 2.0f : 1.0f);
    hit(box(centre.x - 11, centre.y - 11, 22, 22), [action = std::move(action)](Pt) { action(); });
}

void Window::paintStyleBar() {
    const Theme& p = palette();
    Obj* o = byId(selected);
    Tool kind = tool;
    if (o) kind = o->kind == Kind::Text ? Tool::Text : o->kind == Kind::Draw ? (o->highlight ? Tool::Highlight : Tool::Draw) : Tool::Select;
    Style* defaults = kind == Tool::Text ? &settings.text : kind == Tool::Draw ? &settings.draw : kind == Tool::Highlight ? &settings.highlight : nullptr;
    if (!defaults && !o) return;
    Style now = defaults ? *defaults : Style{};
    if (o && o->kind != Kind::Image) now = { o->color, o->font, o->size, o->bold, o->width };

    const bool text = kind == Tool::Text, line = kind == Tool::Draw || kind == Tool::Highlight;
    const bool marker = kind == Tool::Highlight;

    constexpr float WIDTH = 52, ROW_H = 24, ITEM = 28, GAP = 9;
    float height = 12 + (defaults ? ITEM : 0);
    if (text) height += GAP + ITEM + 3 * ROW_H + ITEM;
    if (line) height += GAP + 3 * ROW_H;
    if (o) height += (defaults ? GAP : 0) + 2 * ITEM;

    Box panel = box(view.left + 8, view.top + 12, WIDTH, height);
    fill(panel, p.bar, 11);
    stroke(panel, p.border, 11);
    hit(panel, nullptr, L"", IDC_ARROW);

    const float x = panel.left + 4, w = WIDTH - 8, mid = panel.left + WIDTH / 2;
    float y = panel.top + 6;
    auto separator = [&] { fill(box(x + 8, y + GAP / 2, w - 16, 1), p.border); y += GAP; };
    auto row = [&](float h) { Box b = box(x, y, w, h - 2); y += h; return b; };
    // one above the other: more, the value, less
    auto stepper = [&](float value, float step, float lo, float hi, const wchar_t* more, const wchar_t* less,
                       std::function<void(float)> apply) {
        auto by = [value, lo, hi, apply](float delta) { apply(clampTo(std::round(value) + delta, lo, hi)); };
        iconButton(row(ROW_H), Icon::Plus, FLAT, [by, step] { by(step); }, more);
        wchar_t shown[16];
        swprintf_s(shown, L"%g", std::round(value * 10) / 10);
        label(shown, row(ROW_H), p.text, Align::Center, 12);
        iconButton(row(ROW_H), Icon::Minus, FLAT, [by, step] { by(-step); }, less);
    };

    if (defaults) {
        Box b = row(ITEM);
        Box chip = box(mid - 11, b.top + 2, 22, 22);
        fill(chip, now.color, 5);
        stroke(chip, p.muted, 5);
        hit(b, [this, at = Pt{ panel.right + 8, b.top }, color = now.color](Pt) {
            openPicker(at, color, [this](uint32_t c) {
                applyStyle([c](Style& s) { s.color = c; }, [c](Obj& q) { q.color = c; }, true);
            });
        }, L"Colour");
    }

    if (text) {
        separator();
        button(row(ITEM), fontOf(now.font).label, FLAT | SMALL, [this, current = now.font] {
            HMENU menu = CreatePopupMenu();
            for (int i = 0; i < FONT_COUNT; i++) AppendMenuW(menu, MF_STRING | (i == current ? MF_CHECKED : 0), i + 1, fontOf(i).label);
            POINT at;
            GetCursorPos(&at);
            int chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, at.x, at.y, 0, hwnd, nullptr);
            DestroyMenu(menu);
            if (chosen) applyStyle([chosen](Style& s) { s.font = chosen - 1; }, [chosen](Obj& q) { q.font = chosen - 1; }, true);
        }, L"Font");
        stepper(now.size, 1, 6, 144, L"Larger text", L"Smaller text", [this](float v) {
            applyStyle([v](Style& s) { s.size = v; }, [v](Obj& q) { q.size = v; }, true);
        });
        button(row(ITEM), L"B", now.bold ? ACTIVE : FLAT, [this, bold = !now.bold] {
            applyStyle([bold](Style& s) { s.bold = bold; }, [bold](Obj& q) { q.bold = bold; }, true);
        }, L"Bold");
    }
    if (line) {
        separator();
        stepper(now.width, marker ? 2.0f : 1.0f, 1, 30, L"Thicker", L"Thinner", [this](float v) {
            applyStyle([v](Style& s) { s.width = v; }, [v](Obj& q) { q.width = v; }, true);
        });
    }
    if (o) {
        if (defaults) separator();
        iconButton(row(ITEM), Icon::Copy, FLAT, [this] { duplicate(); }, L"Duplicate (Ctrl+D)");
        iconButton(row(ITEM), Icon::Trash, FLAT | DANGER, [this] { deleteSelected(); }, L"Delete (Del)");
    }
}
