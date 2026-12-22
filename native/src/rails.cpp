// The two rails beside an open document: tools on the left; the panels, page number and zoom on the right.
#include "app.h"
#include <cmath>

constexpr float CELL = 38, CELL_H = 36, STEP = 40;

void Window::paintToolRail() {
    const Theme& p = palette();
    Box rail{ 0, BAR, RAIL, H };
    fill(rail, p.bar);
    fill({ RAIL - 1, BAR, RAIL, H }, p.border);
    hit(rail, nullptr, L"", IDC_ARROW);

    const float x = (RAIL - CELL) / 2;
    float y = BAR + 10;
    auto add = [&](Icon icon, bool on, std::function<void()> action, const wchar_t* tipText) {
        iconButton(box(x, y, CELL, CELL_H), icon, FLAT | (on ? ACTIVE : 0), std::move(action), tipText);
        y += STEP;
    };
    struct Entry { Tool tool; Icon icon; const wchar_t* tip; };
    static const Entry tools[] = {
        { Tool::Select, Icon::Select, L"Select text, move what you added (V)" },
        { Tool::Highlight, Icon::Highlight, L"Highlight (H)" },
        { Tool::Draw, Icon::Draw, L"Draw (D)" },
        { Tool::Text, Icon::Text, L"Write text (T)" },
        { Tool::Erase, Icon::Erase, L"Erase drawings (E)" },
    };
    for (const Entry& e : tools)
        add(e.icon, tool == e.tool, [this, t = e.tool] { t == Tool::Highlight ? toggleMarking() : setTool(t); }, e.tip);
    fill(box(x + 6, y + 2, CELL - 12, 1), p.border);
    y += 8;
    add(Icon::Picture, false, [this] { chooseImage(); }, L"Add an image");
    add(Icon::Sign, false, [this] { openSignatures(); }, L"Your saved signatures");
}

void Window::paintNavRail() {
    const Theme& p = palette();
    const float left = W - RAIL, x = left + (RAIL - CELL) / 2;
    Box rail{ left, BAR, W, H };
    fill(rail, p.bar);
    fill({ left, BAR, left + 1, H }, p.border);
    hit(rail, nullptr, L"", IDC_ARROW);

    float y = BAR + 10;
    static const Icon icons[] = { Icon::Pages, Icon::Contents, Icon::Bookmark };
    static const wchar_t* tips[] = { L"Pages", L"Contents", L"Bookmarks" };
    for (int tab = 0; tab < 3; tab++, y += STEP)
        iconButton(box(x, y, CELL, CELL_H), icons[tab], FLAT | (settings.side && settings.sideTab == tab ? ACTIVE : 0),
                   [this, tab] { showPanel(tab); }, tips[tab]);

    // the rest sits at the bottom, laid out upwards
    y = H - 6;
    auto up = [&](float height) { y -= height; return box(x, y, CELL, height); };
    iconButton(up(CELL_H), Icon::Full, FLAT | (fullscreen ? ACTIVE : 0), [this] { toggleFullscreen(); },
               fullscreen ? L"Leave full screen (F11)" : L"Full screen (F11)");
    iconButton(up(CELL_H), Icon::Minus, FLAT, [this] { setZoom(zoom / 1.2f); }, L"Zoom out (Ctrl+-)");
    button(up(28), std::to_wstring((int)std::lround(zoom * 100)) + L"%", FLAT | SMALL, [this] { setZoom(0, true); }, L"Fit to width (Ctrl+0)");
    iconButton(up(CELL_H), Icon::Plus, FLAT, [this] { setZoom(zoom * 1.2f); }, L"Zoom in (Ctrl++)");
    y -= 9;
    fill(box(x + 6, y + 4, CELL - 12, 1), p.border);
    int page = currentPage();
    iconButton(up(CELL_H), Icon::Down, FLAT, [this] { goToPage(currentPage() + 1); }, L"Next page");
    iconButton(up(CELL_H), Icon::Up, FLAT, [this] { goToPage(currentPage() - 1); }, L"Previous page");
    label(L"/ " + std::to_wstring(doc->count()), up(20), p.muted, Align::Center, 11);
    Box field = up(26);
    showPageNumber(box(left + 3, field.top, RAIL - 6, 26), page);
}
