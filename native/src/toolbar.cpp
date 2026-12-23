// The top bar and its menu.
#include "app.h"
#include <shlobj.h>

void Window::paintToolbar() {
    const Theme& p = palette();
    const float bottom = BAR - 1;
    Box all{ 0, 0, W, bottom };
    fill(all, p.bar);
    fill({ 0, bottom, W, BAR }, p.border);
    hit(all, nullptr, L"", IDC_ARROW);     // clicks on the bar do not reach the pages under it
    paintMainRow();
    // how far into the document the reader is
    if (mode == Mode::View && doc) {
        float range = contentH() - (H - BAR);
        if (range > 0) fill({ 0, bottom, W * clampTo(scrollY / range, 0.0f, 1.0f), bottom + 2 }, p.mark);
    }
}

void Window::paintMainRow() {
    const Theme& p = palette();
    const float y = 10, h = 32;
    bool has = viewing();

    float x = 12;
    auto add = [&](const std::wstring& text, int flags, std::function<void()> action, const std::wstring& tipText = L"") {
        float w = std::max(34.0f, measure(text, 13) + 22);
        button(box(x, y, w, h), text, flags, std::move(action), tipText);
        x += w + 6;
    };
    if (mode == Mode::Merge) {
        add(L"← Back", 0, [this] { setMode(Mode::View); }, L"Back to the document (Esc)");
        label(L"Merge PDFs", { x + 6, y, x + 200, y + h }, p.text, Align::Left, 14, true);
    } else {
        // home keeps the document open: the same button leads back to it
        if (doc) {
            bool home = mode == Mode::Home;
            iconButton(box(x, y, 34, h), Icon::Home, home ? ACTIVE : 0, [this, home] { setMode(home ? Mode::View : Mode::Home); },
                       home ? L"Back to the document (Esc)" : L"Home");
            x += 40;
        }
        add(L"Open", 0, [this] { chooseAndOpen(); }, L"Open (Ctrl+O)");
    }

    float r = W - 12;
    auto addRight = [&](const std::wstring& text, int flags, std::function<void()> action, const std::wstring& tipText, float w = 0) {
        if (!w) w = std::max(34.0f, measure(text, 13) + 22);
        button(box(r - w, y, w, h), text, flags, std::move(action), tipText);
        r -= w + 4;
    };
    if (!has) {
        addRight(L"Aa", looksOpen ? ACTIVE : 0, [this] { looksOpen = true; }, L"Theme");
        if (mode == Mode::Merge && preview.doc) paintPageBox(x + 130, r, preview.current, preview.doc->count());   // past the title
        return;
    }
    auto iconRight = [&](Icon icon, int flags, std::function<void()> action, const std::wstring& tipText) {
        iconButton(box(r - 34, y, 34, h), icon, flags, std::move(action), tipText);
        r -= 38;
    };

    // from the right: menu, theme, save, find, redo, undo
    addRight(L"⋯", FLAT | (menuOpen ? ACTIVE : 0), [this] { menuOpen = true; }, L"Print, merge, close", 36);
    addRight(L"Aa", FLAT | (looksOpen ? ACTIVE : 0), [this] { looksOpen = true; }, L"Theme", 36);
    r -= 6;
    addRight(L"Save", dirty() ? PRIMARY : 0, [this] { save(); }, L"Save, still editable (Ctrl+S)");
    addRight(L"Save engraved", 0, [this] { save(true); }, L"A copy to send: nothing can be moved or removed (Ctrl+Shift+S)");
    r -= 6;
    iconRight(Icon::Find, FLAT | (findOpen ? ACTIVE : 0), [this] { findOpen ? closeFind() : openFind(); }, L"Find (Ctrl+F)");
    iconRight(Icon::Redo, FLAT | (redoStack.empty() ? DISABLED : 0), [this] { undo(true); }, L"Redo (Ctrl+Y)");
    iconRight(Icon::Undo, FLAT | (undoStack.empty() ? DISABLED : 0), [this] { undo(false); }, L"Undo (Ctrl+Z)");
}

void Window::showPageNumber(const Box& field, int page) {
    makeEdit(pageEdit, ES_CENTER | ES_NUMBER);
    if (GetFocus() != pageEdit.hwnd) {
        std::wstring shown = std::to_wstring(page + 1);
        if (textIn(pageEdit) != shown) SetWindowTextW(pageEdit.hwnd, shown.c_str());
    }
    // the edit control is a real window, so it is hidden while something covers the whole view
    if (!signOpen && !passDone && preview.enlarged < 0) place(pageEdit, field);
}

void Window::paintPageBox(float left, float right, int page, int total) {
    const Theme& p = palette();
    const float y = 10, h = 32;
    std::wstring count = L"/ " + std::to_wstring(total);
    float cw = measure(count, 12) + 4, pw = 40 + 54 + cw;
    float at = clampTo((W - pw) / 2, left, std::max(left, right - pw - 6));
    label(L"Page", box(at, y, 34, h), p.muted, Align::Right, 12);
    showPageNumber(box(at + 40, y + 4, 48, h - 8), page);
    label(count, box(at + 94, y, cw, h), p.muted, Align::Left, 12);
}

// drawn by hand so that it follows the dark theme
void Window::paintMenu() {
    if (!menuOpen) return;
    if (!viewing()) { menuOpen = false; return; }
    const Theme& p = palette();
    struct Item { std::wstring text, keys; std::function<void()> action; };
    std::vector<Item> items;
    items.push_back({ L"Print…", L"Ctrl+P", [this] { print(); } });
    // a merge result that was never saved has no file to show
    if (!docPath.empty()) items.push_back({ L"Show in File Explorer", L"", [this] {
        PIDLIST_ABSOLUTE file = fileExists(docPath) ? ILCreateFromPathW(docPath.c_str()) : nullptr;
        bool ok = file && SUCCEEDED(SHOpenFolderAndSelectItems(file, 0, nullptr, 0));
        ILFree(file);
        if (!ok) toast(L"Could not find the file. Was it moved or deleted?", true);
    } });
    items.push_back({ L"Merge PDFs…", L"", [this] { setMode(Mode::Merge); } });
    items.push_back({ L"Close document", L"", [this] {
        if (dirty() && MessageBoxW(hwnd, L"Edits that have not been saved will be lost.\n\nClose this document without saving?",
                                   L"" APP_NAME, MB_ICONWARNING | MB_OKCANCEL | MB_DEFBUTTON2) != IDOK) return;
        closeDocument();
        rememberLast(L"");             // closed on purpose: do not bring it back
    } });

    hit({ 0, 0, W, H }, [this](Pt) { menuOpen = false; }, L"", IDC_ARROW);
    Box panel = box(W - 232, BAR - 5, 220, items.size() * 34.0f + 12);
    fill(panel, p.bar, 10);
    stroke(panel, p.border, 10);
    hit(panel, nullptr, L"", IDC_ARROW);
    float y = panel.top + 6;
    for (auto& item : items) {
        Box row = box(panel.left + 6, y, 208, 34);
        if (inside(row, mouse)) fill(row, p.hover, 6);
        label(item.text, { row.left + 10, row.top, row.right, row.bottom }, p.text, Align::Left);
        label(item.keys, { row.left, row.top, row.right - 10, row.bottom }, p.muted, Align::Right, 12);
        hit(row, [this, row, action = item.action](Pt) {
            drag.up = [this, row, action](Pt at) {
                if (!inside(row, at)) return;
                menuOpen = false;
                action();
            };
        });
        y += 34;
    }
}
