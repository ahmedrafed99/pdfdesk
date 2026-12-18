// The small bar of choices beside selected text: Copy, Highlight, Find. A right click brings it to the pointer.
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

    const float buttonW = 86, width = buttonW * 3 + 8, height = 36;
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
    auto choice = [&](int i, const wchar_t* text, std::function<void()> action, const wchar_t* tipText) {
        button(box(x + 4 + i * buttonW, y + 4, buttonW, height - 8), text, FLAT, std::move(action), tipText);
    };
    choice(0, L"Copy", [this] { copyText(); }, L"Ctrl+C");
    choice(1, L"Highlight", [this] { highlightSelection(); }, L"");
    choice(2, L"Find", [this] { findSelection(); }, L"Find this text in the document");
}
