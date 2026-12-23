// Colour, size and the like, where the work is: a bar right under the text, drawing, highlight or picture that is
// selected or was just made. With nothing to hang on to, the tool's own settings sit beside the tool rail.
#include "app.h"
#include <cmath>

constexpr DWORD FRESH_WAIT_MS = 500;    // strokes in quick succession, as in handwriting, are not interrupted
constexpr float FRESH_REACH = 160;      // the bar of something just made leaves when the pointer goes further off

void Window::swatch(Pt centre, uint32_t color, bool on, std::function<void()> action) {
    const Theme& p = palette();
    D2D1_POINT_2F c{ centre.x, centre.y };
    brush->SetColor(ColorF(color));
    rt->FillEllipse(D2D1::Ellipse(c, 8, 8), brush);
    brush->SetColor(ColorF(on ? p.on : p.border));
    rt->DrawEllipse(D2D1::Ellipse(c, 10, 10), brush, on ? 2.0f : 1.0f);
    hit(box(centre.x - 11, centre.y - 11, 22, 22), [action = std::move(action)](Pt) { action(); });
}

void Window::chooseFont(int current) {
    HMENU menu = CreatePopupMenu();
    for (int i = 0; i < FONT_COUNT; i++) AppendMenuW(menu, MF_STRING | (i == current ? MF_CHECKED : 0), i + 1, fontOf(i).label);
    POINT at;
    GetCursorPos(&at);
    int chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, at.x, at.y, 0, hwnd, nullptr);
    DestroyMenu(menu);
    if (chosen) applyStyle([chosen](Style& s) { s.font = chosen - 1; }, [chosen](Obj& q) { q.font = chosen - 1; }, true);
}

void Window::resizeText(float by) {
    Obj* o = byId(selected);
    if (!o || o->kind != Kind::Text) return;
    const float v = clampTo(std::round(o->size) + by, 6.0f, 144.0f);
    applyStyle([v](Style& s) { s.size = v; }, [v](Obj& q) { q.size = v; }, true);
}

/* ---------- what was just made ---------- */

void Window::justMade(std::vector<int> ids) {
    fresh = std::move(ids);
    freshAt = mouse;
    freshSince = GetTickCount();
    freshArea = {};
    SetTimer(hwnd, TIMER_FRESH, FRESH_WAIT_MS, nullptr);
}

void Window::forgetFresh() {
    if (fresh.empty()) return;
    fresh.clear();
    invalidate();
}

void Window::reachFresh(Pt p) {
    if (fresh.empty() || picker.open || !widthOf(freshArea)) return;
    const float dx = std::max({ freshArea.left - p.x, p.x - freshArea.right, 0.0f });
    const float dy = std::max({ freshArea.top - p.y, p.y - freshArea.bottom, 0.0f });
    if (std::hypot(dx, dy) > FRESH_REACH) forgetFresh();
}

// what the bar acts on: the selected object, or else what was just made
std::vector<int> Window::barTargets() {
    if (byId(selected)) return { selected };
    std::vector<int> ids;
    for (int id : fresh)
        if (byId(id)) ids.push_back(id);
    return ids;
}

/* ---------- the bar under an object ---------- */

void Window::paintObjectBar() {
    const std::vector<int> ids = barTargets();
    if (ids.empty()) return;
    const bool made = !byId(selected);
    if (made && GetTickCount() - freshSince < FRESH_WAIT_MS) return;
    const Theme& p = palette();
    const Obj& o = *byId(ids.back());
    const Box page = pageBox(o.page), own = objectBox(o);
    const Box at{ page.left + own.left * zoom, page.top + own.top * zoom, page.left + own.right * zoom, page.top + own.bottom * zoom };
    if (at.bottom < view.top || at.top > view.bottom) return;       // scrolled out of sight

    const bool text = o.kind == Kind::Text, marker = o.kind == Kind::Draw && o.highlight, pen = o.kind == Kind::Draw && !o.highlight;
    constexpr float HEIGHT = 38, ITEM = 30, DOT = 24, FONT_W = 52, VALUE_W = 30, RULE = 9, PAD = 4, BELOW = 14;    // clear of the size handle
    float width = 2 * PAD + (made ? 1 : 2) * ITEM;                  // delete, and duplicate once it is selected
    if (text) width += ITEM + FONT_W + ITEM + RULE + 2 * ITEM + VALUE_W + RULE;
    if (pen) width += ITEM + RULE + 2 * ITEM + VALUE_W + RULE;
    if (marker) width += std::size(MARKERS) * DOT + ITEM + RULE;
    float y = at.bottom + BELOW;
    if (y + HEIGHT > H - 8) y = at.top - HEIGHT - 8;
    // under the pointer when just made, so that it is at hand; else under the object's start
    const float x = clampTo(made ? freshAt.x - width / 2 : at.left, view.left + 8, std::max(view.left + 8, view.right - width - 8));
    const Box panel = box(x, y, width, HEIGHT);
    if (made) freshArea = { std::min(panel.left, at.left), std::min(panel.top, at.top), std::max(panel.right, at.right), std::max(panel.bottom, at.bottom) };
    fill(panel, p.bar, 10);
    stroke(panel, p.border, 10);
    hit(panel, nullptr, L"", IDC_ARROW);

    float along = panel.left + PAD;
    auto next = [&](float w) { Box b = box(along, panel.top + PAD, w, ITEM); along += w; return b; };
    auto rule = [&] { fill(box(along + RULE / 2, panel.top + 9, 1, HEIGHT - 18), p.border); along += RULE; };
    auto recolor = [this](uint32_t c) { applyStyle([c](Style& s) { s.color = c; }, [c](Obj& q) { q.color = c; }, true); };
    const Pt under{ panel.left, panel.bottom + 6 };

    if (marker) {
        for (uint32_t color : MARKERS) {
            const Box cell = next(DOT);
            swatch({ (cell.left + cell.right) / 2, (cell.top + cell.bottom) / 2 }, color, o.color == color, [recolor, color] { recolor(color); });
        }
        iconButton(next(ITEM), Icon::Plus, FLAT, [this, under, recolor, color = o.color] { openPicker(under, color, recolor); }, L"More colours");
        rule();
    } else if (text || pen) {
        const Box cell = next(ITEM);
        const Box chip = box(cell.left + 5, cell.top + 5, 20, 20);
        fill(chip, o.color, 5);
        stroke(chip, p.muted, 5);
        hit(cell, [this, under, recolor, color = o.color](Pt) { openPicker(under, color, recolor); }, L"Colour");
    }
    // less, the value, more
    auto stepper = [&](float value, const wchar_t* less, const wchar_t* more, std::function<void(float)> by) {
        iconButton(next(ITEM), Icon::Minus, FLAT, [by] { by(-1); }, less);
        wchar_t shown[16];
        swprintf_s(shown, L"%g", std::round(value * 10) / 10);
        label(shown, next(VALUE_W), p.text, Align::Center, 12);
        iconButton(next(ITEM), Icon::Plus, FLAT, [by] { by(1); }, more);
    };
    if (text) {
        button(next(FONT_W), fontOf(o.font).label, FLAT | SMALL, [this, current = o.font] { chooseFont(current); }, L"Font");
        button(next(ITEM), L"B", o.bold ? ACTIVE : FLAT, [this, bold = !o.bold] {
            applyStyle([bold](Style& s) { s.bold = bold; }, [bold](Obj& q) { q.bold = bold; }, true);
        }, L"Bold");
        rule();
        stepper(o.size, L"Smaller text (Ctrl+[)", L"Larger text (Ctrl+])", [this](float by) { resizeText(by); });
        rule();
    }
    if (pen) {
        rule();
        stepper(o.width, L"Thinner", L"Thicker", [this, width = o.width](float by) {
            const float v = clampTo(std::round(width) + by, 1.0f, 30.0f);
            applyStyle([v](Style& s) { s.width = v; }, [v](Obj& q) { q.width = v; }, true);
        });
        rule();
    }
    if (!made) iconButton(next(ITEM), Icon::Copy, FLAT, [this] { duplicate(); }, L"Duplicate (Ctrl+D)");
    iconButton(next(ITEM), Icon::Trash, FLAT | DANGER, [this, made, ids] {
        if (!made) return deleteSelected();
        for (int id : ids) removeObject(id);
        forgetFresh();
        commit();
    }, L"Delete (Del)");
}

/* ---------- the tool's settings, beside the rail ---------- */

void Window::paintStyleBar() {
    if (byId(selected)) return paintObjectBar();
    paintObjectBar();
    const Theme& p = palette();
    Style* defaults = tool == Tool::Text ? &settings.text : tool == Tool::Draw ? &settings.draw : tool == Tool::Highlight ? &settings.highlight : nullptr;
    if (!defaults) return;
    const Style now = *defaults;
    const bool text = tool == Tool::Text, marker = tool == Tool::Highlight;

    constexpr float WIDTH = 52, ROW_H = 24, ITEM = 28, GAP = 9;
    const float height = 12 + ITEM + GAP + (text ? ITEM + 3 * ROW_H + ITEM : 3 * ROW_H);
    Box panel = box(view.left + 8, view.top + 12, WIDTH, height);
    fill(panel, p.bar, 11);
    stroke(panel, p.border, 11);
    hit(panel, nullptr, L"", IDC_ARROW);

    const float x = panel.left + 4, w = WIDTH - 8, mid = panel.left + WIDTH / 2;
    float y = panel.top + 6;
    auto separator = [&] { fill(box(x + 8, y + GAP / 2, w - 16, 1), p.border); y += GAP; };
    auto row = [&](float h) { Box b = box(x, y, w, h - 2); y += h; return b; };
    // these set the tool, and leave alone what was made before
    auto set = [this](std::function<void(Style&)> change) {
        forgetFresh();
        applyStyle(change, [](Obj&) {}, true);
    };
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

    const Box first = row(ITEM);
    const Box chip = box(mid - 11, first.top + 2, 22, 22);
    fill(chip, now.color, 5);
    stroke(chip, p.muted, 5);
    hit(first, [this, set, at = Pt{ panel.right + 8, first.top }, color = now.color](Pt) {
        forgetFresh();
        openPicker(at, color, [set](uint32_t c) { set([c](Style& s) { s.color = c; }); });
    }, L"Colour");

    separator();
    if (text) {
        button(row(ITEM), fontOf(now.font).label, FLAT | SMALL, [this, current = now.font] { chooseFont(current); }, L"Font");
        stepper(now.size, 1, 6, 144, L"Larger text", L"Smaller text", [set](float v) { set([v](Style& s) { s.size = v; }); });
        button(row(ITEM), L"B", now.bold ? ACTIVE : FLAT, [set, bold = !now.bold] { set([bold](Style& s) { s.bold = bold; }); }, L"Bold");
    } else
        stepper(now.width, marker ? 2.0f : 1.0f, 1, 30, L"Thicker", L"Thinner", [set](float v) { set([v](Style& s) { s.width = v; }); });
}
