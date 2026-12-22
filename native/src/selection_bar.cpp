// The small bar of choices beside selected text: highlight colours, copy, find, bookmark. A right click brings it to the pointer.
#include "app.h"

void Window::showSelectionBarAt(Pt p) {
    if (!doc || !hasTextSelection() || !inside(view, p)) return;
    barAt = p;
    invalidate();
}

void Window::findSelection() {
    std::wstring text = selectedText();
    // the find field holds one line
    text = text.substr(0, text.find_first_of(L"\r\n"));
    size_t from = text.find_first_not_of(L' '), to = text.find_last_not_of(L' ');
    if (from == std::wstring::npos) return;
    query = text.substr(from, to - from + 1);
    found.clear();
    selA = selB = {};
    openFind();
}

void Window::paintSelectionBar() {
    // not while the text is still being dragged over
    if (!hasTextSelection() || (drag && drag.move)) return;
    bool forward = selA.page < selB.page || (selA.page == selB.page && selA.at < selB.at);
    TextPos first = forward ? selA : selB, last = forward ? selB : selA;
    auto lineOf = [&](const TextPos& at, Box& out) {
        auto rects = doc->textRects(at.page, at.at, 1);
        if (rects.empty()) return false;
        Box page = pageBox(at.page);
        out = { page.left + rects[0].x0 * zoom, page.top + rects[0].y0 * zoom, page.left + rects[0].x1 * zoom, page.top + rects[0].y1 * zoom };
        return true;
    };
    Box start, end;
    if (!lineOf(first, start) || !lineOf(last, end) || end.bottom < view.top || start.top > view.bottom) return;

    constexpr float dot = 24, cell = 34, height = 36;
    const float width = 4 + (std::size(MARKERS) + 1) * dot + 9 + 3 * cell + 4;
    float x = barAt ? barAt->x : start.left;
    float y = barAt ? barAt->y - height - 6 : start.top - height - 6;
    if (y < view.top + 6) y = barAt ? barAt->y + 10 : end.bottom + 6;
    x = clampTo(x, view.left + 6, std::max(view.left + 6, view.right - width - 18));
    y = clampTo(y, view.top + 6, std::max(view.top + 6, view.bottom - height - 6));

    const Theme& p = palette();
    Box bar = box(x, y, width, height);
    fill(bar, p.bar, 9);
    stroke(bar, p.edge, 9);
    hit(bar, nullptr, L"", IDC_ARROW);
    float at = x + 4;
    // the ring shows what the selected text is highlighted with: the same colour again takes it off
    auto marked = markedColor(selectedLines());
    auto mark = [this](uint32_t color) {
        settings.highlight.color = color;
        saveSettings();
        highlightSelection(true);
    };
    for (uint32_t color : MARKERS) {
        swatch({ at + dot / 2, y + height / 2 }, color, marked == color, [mark, color] { mark(color); });
        at += dot;
    }
    uint32_t current = marked.value_or(settings.highlight.color);
    iconButton(box(at, y + 6, dot, dot), Icon::Plus, FLAT,
               [this, mark, current, under = Pt{ x, y + height + 6 }] { openPicker(under, current, mark); }, L"More colours");
    at += dot;
    fill(box(at + 4, y + 8, 1, height - 16), p.border);
    at += 9;
    auto choice = [&](Icon icon, std::function<void()> action, const wchar_t* tipText) {
        iconButton(box(at, y + 4, cell, height - 8), icon, FLAT, std::move(action), tipText);
        at += cell;
    };
    choice(Icon::Copy, [this] { copyText(); }, L"Copy (Ctrl+C)");
    choice(Icon::Find, [this] { findSelection(); }, L"Find this text in the document");
    choice(Icon::Bookmark, [this, page = first.page] { toggleMark(page); }, L"Bookmark this page (Ctrl+B)");
}
