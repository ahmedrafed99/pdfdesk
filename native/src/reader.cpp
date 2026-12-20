// Reading features: sidebar (pages, contents, bookmarks), find, text selection, links and printing.
#include "app.h"
#include <commdlg.h>
#include <shellapi.h>
#include <fpdf_flatten.h>
#include <cmath>

void Window::readerOpened() {
    contents.reset(doc->outline());
    markKey = wide(sha256Hex(doc->bytes()));
    loadMarks();
    sideScroll = 0;
    sidePage = -1;
    selA = selB = {};
    restorePlace();
    if (findOpen) startSearch();
}

void Window::readerClosed() {
    KillTimer(hwnd, TIMER_PLACE);
    marks.clear();
    contents.reset({});
    markKey.clear();
    renaming = -1;
    for (auto& t : thumbs) release(t.second);
    thumbs.clear();
    wantedThumbs.clear();
    selA = selB = {};
    query.clear();
    if (findEdit.hwnd) SetWindowTextW(findEdit.hwnd, L"");
    closeFind();
}

/* ================= Bookmarks (kept per document, across restarts) ================= */
// the file's own content identifies it, so renaming or moving it keeps the bookmarks
static std::wstring markFile(const std::wstring& key) { return dataDir(L"bookmarks") + L"\\" + key + L".txt"; }

void Window::loadMarks() {
    marks.clear();
    Bytes data;
    if (!readFile(markFile(markKey), data)) return;
    std::wstring all = wide(std::string(data.begin(), data.end()));
    for (size_t from = 0; from < all.size();) {
        size_t to = all.find(L'\n', from);
        if (to == std::wstring::npos) to = all.size();
        std::wstring line = all.substr(from, to - from);
        from = to + 1;
        size_t tab = line.find(L'\t');
        if (tab == std::wstring::npos) continue;
        int page = _wtoi(line.c_str());
        if (page >= 0 && page < doc->count()) marks.push_back({ page, line.substr(tab + 1) });
    }
}

void Window::saveMarks(const std::wstring& keyName) {
    if (keyName.empty()) return;
    if (marks.empty()) { DeleteFileW(markFile(keyName).c_str()); return; }
    std::wstring all;
    for (auto& m : marks) all += std::to_wstring(m.page) + L"\t" + m.label + L"\n";
    std::string bytes = utf8(all);
    if (!writeFileSafe(markFile(keyName), bytes.data(), bytes.size())) toast(L"Could not save the bookmark", true);
}

bool Window::marked(int page) const {
    for (auto& m : marks)
        if (m.page == page) return true;
    return false;
}

void Window::toggleMark(int page) {
    if (!doc) return;
    finishRename(true);
    auto it = std::find_if(marks.begin(), marks.end(), [page](const Mark& m) { return m.page == page; });
    bool removed = it != marks.end();
    if (removed) marks.erase(it);
    else {
        marks.push_back({ page, L"Page " + std::to_wstring(page + 1) });
        std::sort(marks.begin(), marks.end(), [](const Mark& a, const Mark& b) { return a.page < b.page; });
    }
    saveMarks(markKey);
    std::wstring n = std::to_wstring(page + 1);
    toast(removed ? L"Bookmark removed from page " + n : L"Page " + n + L" bookmarked");
}

void Window::finishRename(bool keep) {
    if (renaming < 0) return;
    int i = renaming;
    renaming = -1;
    if (keep && i < (int)marks.size()) {
        std::wstring s = textIn(markEdit);
        if (s.find_first_not_of(L' ') == std::wstring::npos) s = L"Page " + std::to_wstring(marks[i].page + 1);
        marks[i].label = s;
        saveMarks(markKey);
    }
    invalidate();
}

/* ================= Reading position (kept per document, like bookmarks) ================= */
static std::wstring placeFile(const std::wstring& key) { return dataDir(L"places") + L"\\" + key + L".txt"; }

// saved shortly after the view stops moving, so it survives even if the window is never closed properly
void Window::watchPlace() {
    if (scrollX == placeSeen[0] && scrollY == placeSeen[1] && zoom == placeSeen[2]) return;
    placeSeen[0] = scrollX;
    placeSeen[1] = scrollY;
    placeSeen[2] = zoom;
    SetTimer(hwnd, TIMER_PLACE, 800, nullptr);
}

// the page at the top of the view and how far into it, in page points, so it holds at any zoom or window size
void Window::savePlace(const std::wstring& keyName) {
    if (!doc || keyName.empty()) return;
    int page = 0;
    while (page + 1 < doc->count() && pageTop(page + 1) <= view.top) page++;
    float into = (view.top - pageTop(page)) / zoom;
    std::string s = std::to_string(page) + " " + std::to_string(into) + " " + std::to_string(zoom) + " " +
                    (fit ? "1 " : "0 ") + std::to_string(scrollX);
    writeFileSafe(placeFile(keyName), s.data(), s.size());
}

void Window::restorePlace() {
    Bytes data;
    if (!readFile(placeFile(markKey), data)) return;
    std::string s(data.begin(), data.end());
    int page = 0, fitted = 1;
    float into = 0, z = 1, x = 0;
    if (sscanf_s(s.c_str(), "%d %f %f %d %f", &page, &into, &z, &fitted, &x) != 5) return;
    if (page < 0 || page >= doc->count() || !std::isfinite(into) || !std::isfinite(z) || !std::isfinite(x)) return;
    fit = fitted != 0;
    zoom = fit ? fitZoom() : clampTo(z, 0.25f, 4.0f);
    scrollX = x;
    scrollY = 0;
    scrollY = pageTop(page) + into * zoom - view.top;
    clampScroll();
    if (scrollY > 0) toast(L"Resumed at page " + std::to_wstring(currentPage() + 1));   // the number the toolbar shows
}

/* ================= Sidebar ================= */
void Window::toggleSide() {
    finishRename(true);
    settings.side = !settings.side;
    saveSettings();
    view.left = sideWidth();
    if (doc && fit) setZoom(0, true);
    invalidate();
}

// an entry that leads nowhere is only a heading, so clicking it folds or unfolds it
void Window::openEntry(int i) {
    if (i >= (int)contents.items().size()) return;
    OutlineItem item = contents.items()[i];
    if (item.page >= 0) goToPage(item.page);
    else if (!item.url.empty()) followLink(-1, item.url);
    else { contents.toggle(i); invalidate(); }
}

void Window::paintSidebar(float top) {
    const Theme& p = palette();
    Box all{ 0, top, 210, H };
    fill(all, p.side);
    hit(all, nullptr, L"", IDC_ARROW);
    float start = top + 35, avail = H - start;
    wantedThumbs.clear();
    rt->PushAxisAlignedClip({ 0, start, 209, H }, D2D1_ANTIALIAS_MODE_ALIASED);
    auto shown = [&](const Box& b) { return b.bottom > start && b.top < H; };
    auto row = [&](Box b, std::function<void()> action, const std::wstring& tipText = L"") {
        b.top = std::max(b.top, start);
        hit(b, [action](Pt) { action(); }, tipText);
    };
    uint32_t accent = p.mark;

    if (settings.sideTab == 0) {
        int current = currentPage();
        float y = 8;
        std::vector<float> at(doc->count() + 1);
        for (int i = 0; i < doc->count(); i++) {
            at[i] = y;
            y += std::min(240.0f, 120 * doc->size(i).h / doc->size(i).w) + 28;
        }
        at[doc->count()] = y;
        sideContent = y;
        // follow the page being read
        if (current != sidePage) {
            sidePage = current;
            if (at[current] < sideScroll) sideScroll = at[current] - 8;
            else if (at[current + 1] > sideScroll + avail) sideScroll = at[current + 1] - avail;
        }
        sideScroll = clampTo(sideScroll, 0.0f, std::max(0.0f, sideContent - avail));
        for (int i = 0; i < doc->count(); i++) {
            float h = at[i + 1] - at[i] - 28, w = std::min(120.0f, h * doc->size(i).w / doc->size(i).h);
            Box b = box((210 - w) / 2, start + at[i] - sideScroll, w, h);
            if (!shown({ 0, b.top, 210, b.bottom + 20 })) continue;
            auto t = thumbs.find(i);
            if (t != thumbs.end() && t->second) rt->DrawBitmap(t->second, b);
            else {
                fill(b, pagesToned() ? p.page : 0xffffff);
                wantedThumbs.push_back(i);
            }
            Box ring{ b.left - 2, b.top - 2, b.right + 2, b.bottom + 2 };
            if (i == current) stroke(ring, accent, 0, 2.5f);
            else stroke(ring, inside(ring, mouse) ? p.muted : p.border);
            label(std::to_wstring(i + 1), box(0, b.bottom + 3, 210, 18), p.muted, Align::Center, 12);
            row({ b.left - 8, b.top - 4, b.right + 8, b.bottom + 22 }, [this, i] { goToPage(i); });
        }
    } else if (settings.sideTab == 1) {
        const auto& items = contents.items();
        sideContent = contents.rows().size() * 28.0f + 16;
        sideScroll = clampTo(sideScroll, 0.0f, std::max(0.0f, sideContent - avail));
        if (items.empty()) label(L"This PDF has no table of contents.", box(10, start + 8, 192, 24), p.muted, Align::Left, 11);
        float arrow = contents.folds() ? 16.0f : 0.0f, y = start + 8 - sideScroll;
        for (int i : contents.rows()) {
            Box b = box(6, y, 196, 26);
            y += 28;
            if (!shown(b)) continue;
            if (inside(b, mouse)) fill(b, p.hover, 5);
            const OutlineItem& item = items[i];
            float x = b.left + 4 + item.depth * 13.0f;
            label(item.title, { x + arrow + 2, b.top, b.right - 4, b.bottom }, p.text, Align::Left, 12);
            row(b, [this, i] { openEntry(i); }, item.title);
            if (!contents.hasChildren(i)) continue;
            Box fold{ x, b.top, x + arrow, b.bottom };
            label(contents.isOpen(i) ? L"▾" : L"▸", fold, inside(fold, mouse) ? p.text : p.muted, Align::Center, 12);
            row({ b.left, b.top, fold.right, b.bottom }, [this, i] { contents.toggle(i); invalidate(); },
                contents.isOpen(i) ? L"Collapse" : L"Expand");
        }
    } else {
        sideContent = 50 + marks.size() * 32.0f;
        sideScroll = clampTo(sideScroll, 0.0f, std::max(0.0f, sideContent - avail));
        float y = start + 8 - sideScroll;
        Box add = box(10, y, 188, 28);
        button(add, L"Bookmark this page", SMALL, [this] { toggleMark(currentPage()); });
        y += 40;
        if (marks.empty()) {
            label(L"No bookmarks yet. Press Ctrl+B to", box(10, y, 192, 18), p.muted, Align::Left, 11);
            label(L"bookmark the page you are reading.", box(10, y + 18, 192, 18), p.muted, Align::Left, 11);
        }
        for (size_t i = 0; i < marks.size(); i++, y += 32) {
            if (!shown(box(0, y, 210, 28))) continue;
            int page = marks[i].page;
            Box number = box(8, y + 2, 32, 24);
            fill(number, p.accent, 6);
            label(std::to_wstring(page + 1), number, p.onAccent, Align::Center, 11, true);
            row(number, [this, page] { goToPage(page); }, L"Go to page " + std::to_wstring(page + 1));
            Box name = box(44, y + 1, 110, 26);
            if (renaming == (int)i && y >= start) place(markEdit, name);
            else {
                if (inside(name, mouse)) fill(name, p.hover, 5);
                label(marks[i].label, { name.left + 5, name.top, name.right, name.bottom }, p.text, Align::Left, 12);
                row(name, [this, page] { goToPage(page); }, marks[i].label);
            }
            if (y >= start) {
                button(box(156, y + 2, 22, 24), L"✎", FLAT | SMALL, [this, i] {
                    finishRename(true);
                    if (i >= marks.size()) return;
                    makeEdit(markEdit, 0);
                    SetWindowTextW(markEdit.hwnd, marks[i].label.c_str());
                    renaming = (int)i;
                    invalidate();
                    UpdateWindow(hwnd);
                    SetFocus(markEdit.hwnd);
                    SendMessageW(markEdit.hwnd, EM_SETSEL, 0, -1);
                }, L"Rename");
                button(box(180, y + 2, 22, 24), L"✕", FLAT | SMALL | DANGER, [this, page] { toggleMark(page); }, L"Remove bookmark");
            }
        }
    }
    scrollbar({ 197, start, 209, H }, sideContent, avail, sideScroll);
    rt->PopAxisAlignedClip();

    // drawn last so scrolled rows never cover the tabs
    Box tabs{ 0, top, 209, start - 1 };
    fill(tabs, p.side);
    hit(tabs, nullptr, L"", IDC_ARROW);
    static const wchar_t* names[] = { L"Pages", L"Contents", L"Bookmarks" };
    for (int t = 0; t < 3; t++) {
        Box b = box(t * 69.6f, top, 69.6f, 34);
        bool on = settings.sideTab == t;
        label(names[t], b, on ? p.text : p.muted, Align::Center, 11.5f, on);
        if (on) fill({ b.left + 4, b.bottom - 2, b.right - 4, b.bottom }, accent);
        hit(b, [this, t](Pt) { finishRename(true); settings.sideTab = t; sideScroll = 0; sidePage = -1; saveSettings(); invalidate(); });
    }
    fill({ 0, start - 1, 209, start }, p.border);
    fill({ 209, top, 210, H }, p.border);
}

void Window::renderThumb() {
    if (!doc || !rt || !settings.side || settings.sideTab != 0) return;
    for (int i : wantedThumbs) {
        if (i >= doc->count() || thumbs.count(i)) continue;
        PageSize s = doc->size(i);
        float h = std::min(240.0f, 120 * s.h / s.w), w = std::min(120.0f, h * s.w / s.h);
        Image img;
        img.w = std::max(1, (int)(w * scale));
        img.h = std::max(1, (int)(h * scale));
        if (thumbs.size() > 80) {
            for (auto& t : thumbs) release(t.second);
            thumbs.clear();
        }
        ID2D1Bitmap* bitmap = nullptr;
        if (doc->render(i, img.w, img.h, 0, 0, img)) {
            tonePage(*doc, img, i, img.w, img.h, 0, 0);
            bitmap = upload(img);
        }
        thumbs[i] = bitmap;
        invalidate();
        return;
    }
}

/* ================= Find ================= */
void Window::openFind() {
    if (!doc) return;
    findOpen = true;
    makeEdit(findEdit, 0);
    if (textIn(findEdit) != query) SetWindowTextW(findEdit.hwnd, query.c_str());
    invalidate();
    UpdateWindow(hwnd);
    SetFocus(findEdit.hwnd);
    SendMessageW(findEdit.hwnd, EM_SETSEL, 0, -1);
    if (!query.empty() && found.empty()) startSearch();
}

void Window::closeFind() {
    findOpen = false;
    searching = -1;
    foundAt = -1;
    found.clear();
    KillTimer(hwnd, TIMER_SEARCH);
    KillTimer(hwnd, TIMER_FIND);
    invalidate();
}

void Window::startSearch() {
    found.clear();
    foundAt = -1;
    searching = -1;
    if (doc && findOpen && !query.empty()) {
        searching = 0;
        searchFrom = currentPage();
        searchMore();
    }
    invalidate();
}

// works through the pages a slice at a time so a long document does not freeze the window
void Window::searchMore() {
    if (searching < 0 || !doc) return;
    ULONGLONG start = GetTickCount64();
    while (searching < doc->count() && GetTickCount64() - start < 30) {
        for (auto& h : doc->find(searching, query)) found.push_back({ searching, h.first, h.second });
        searching++;
    }
    bool done = searching >= doc->count();
    if (foundAt < 0 && !found.empty()) {
        for (size_t i = 0; i < found.size(); i++)
            if (found[i].page >= searchFrom) { foundAt = (int)i; break; }
        if (foundAt < 0 && done) foundAt = 0;
        if (foundAt >= 0) showHit();
    }
    if (done) searching = -1;
    else SetTimer(hwnd, TIMER_SEARCH, USER_TIMER_MINIMUM, nullptr);
    invalidate();
}

void Window::stepFind(int by) {
    if (found.empty()) { if (searching < 0) startSearch(); return; }
    int n = (int)found.size();
    foundAt = ((foundAt + by) % n + n) % n;
    showHit();
}

void Window::showHit() {
    if (!doc || foundAt < 0 || foundAt >= (int)found.size()) return;
    FindHit h = found[foundAt];
    auto rects = doc->textRects(h.page, h.start, h.count);
    if (rects.empty()) return goToPage(h.page);
    Box b = pageBox(h.page);
    float y = b.top + rects[0].y0 * zoom, x = b.left + rects[0].x0 * zoom;
    scrollY += y - (view.top + view.bottom) / 2;
    if (x < view.left + 20 || x > view.right - 60) scrollX += x - (view.left + view.right) / 2;
    clampScroll();
    invalidate();
}

void Window::paintFindBar(float top) {
    const Theme& p = palette();
    Box bar = box(W - 410, top + 8, 390, 44);
    fill(bar, p.bar, 10);
    stroke(bar, p.border, 10);
    hit(bar, nullptr, L"", IDC_ARROW);
    makeEdit(findEdit, 0);
    if (!signOpen && !passDone) place(findEdit, box(bar.left + 10, bar.top + 8, 180, 28));
    std::wstring count;
    if (!query.empty()) {
        if (!found.empty()) count = std::to_wstring(foundAt + 1) + L" / " + std::to_wstring(found.size()) + (searching >= 0 ? L"…" : L"");
        else count = searching >= 0 ? L"…" : L"No results";
    }
    label(count, box(bar.left + 196, bar.top + 8, 86, 28), p.muted, Align::Center, 12);
    button(box(bar.left + 286, bar.top + 8, 30, 28), L"↑", 0, [this] { stepFind(-1); }, L"Previous (Shift+Enter)");
    button(box(bar.left + 320, bar.top + 8, 30, 28), L"↓", 0, [this] { stepFind(1); }, L"Next (Enter)");
    button(box(bar.left + 354, bar.top + 8, 30, 28), L"✕", FLAT, [this] { closeFind(); }, L"Close (Esc)");
}

/* ================= Text selection and links ================= */
static bool before(const TextPos& a, const TextPos& b) { return a.page < b.page || (a.page == b.page && a.at < b.at); }

bool Window::hasTextSelection() const {
    return selA.page >= 0 && selB.page >= 0 && selA.at >= 0 && selB.at >= 0;     // both ends are included
}

static bool selectedSpan(Document& doc, const TextPos& a, const TextPos& b, int page, int& start, int& count) {
    if (page < a.page || page > b.page) return false;
    Document::Page* p = doc.page(page);
    if (!p || !p->text) return false;
    start = page == a.page ? a.at : 0;
    int end = page == b.page ? b.at + 1 : FPDFText_CountChars(p->text);
    count = end - start;
    return count > 0;
}

void Window::paintHighlights(int page, const Box& b) {
    auto paintRects = [&](int start, int count, uint32_t color, float alpha) {
        for (auto& r : doc->textRects(page, start, count))
            fill({ b.left + r.x0 * zoom, b.top + r.y0 * zoom, b.left + r.x1 * zoom, b.top + r.y1 * zoom }, color, 0, alpha);
    };
    auto it = std::lower_bound(found.begin(), found.end(), page, [](const FindHit& h, int n) { return h.page < n; });
    for (; it != found.end() && it->page == page; ++it) {
        bool current = it - found.begin() == foundAt;
        paintRects(it->start, it->count, current ? palette().foundAt : palette().found, current ? 0.55f : 0.4f);
    }
    if (hasTextSelection()) {
        TextPos a = selA, z = selB;
        if (before(z, a)) std::swap(a, z);
        int start, count;
        if (selectedSpan(*doc, a, z, page, start, count)) paintRects(start, count, palette().select, 0.3f);
    }
}

void Window::selectAll() {
    if (!doc) return;
    // the ends must sit on pages that have text: covers and scans have none
    int first = 0, last = doc->count() - 1;
    while (first <= last && !hasText(first)) first++;
    while (last > first && !hasText(last)) last--;
    if (first > last) return toast(L"There is no text to select");
    selA = { first, 0 };
    selB = { last, FPDFText_CountChars(doc->page(last)->text) - 1 };
    barAt.reset();
}

std::pair<int, int> Window::clickedSpan(int page, int at) {
    if (at < 0) return { -1, -1 };
    if (clicks == 2) return doc->wordAt(page, at);
    if (clicks == 3) return doc->lineAt(page, at);
    return { at, at };
}

void Window::startTextSelection(int page, Pt at) {
    auto [first, last] = clickedSpan(page, doc->charAt(page, at.x, at.y, 3));
    // a single click selects nothing until the pointer moves
    selA = selB = {};
    if (clicks > 1 && first >= 0) { selA = { page, first }; selB = { page, last }; }
    barAt.reset();
    Pt from = mouse;
    auto moved = std::make_shared<bool>(false);
    // what was pressed on: dragging keeps it selected and grows by the same unit
    auto start = std::make_shared<std::pair<TextPos, TextPos>>(TextPos{ page, first }, TextPos{ page, last });
    drag.move = [this, from, moved, start](Pt p) {
        if (!doc) return;
        if (!*moved && std::hypot(p.x - from.x, p.y - from.y) < 4) return;
        *moved = true;
        if (p.y > view.bottom - 18) scrollBy(0, 24);
        else if (p.y < view.top + 18) scrollBy(0, -24);
        int over = pageAt(p);
        if (over < 0) return;
        Pt q = toPage(over, p);
        auto [lo, hi] = clickedSpan(over, doc->charAt(over, q.x, q.y, 14));
        if (lo < 0) return;
        auto& [a, b] = *start;
        if (a.at < 0) { a = { over, lo }; b = { over, hi }; }        // pressed beside the text
        bool back = before({ over, lo }, a);
        selA = back ? b : a;
        selB = back ? TextPos{ over, lo } : TextPos{ over, hi };
    };
    drag.up = [this, page, at, moved](Pt) {
        if (*moved || !doc || clicks > 1) return;
        int target;
        std::string url;
        if (!doc->linkAt(page, at.x, at.y, target, url)) return;
        if (target < 0) return followLink(page, url);
        clicks = 0;                    // the pages are about to move: the next press starts afresh
        goToPage(target);
    };
}

/* ================= Highlighting while reading ================= */
bool Window::hasText(int page) {
    Document::Page* p = doc->page(page);
    return p && p->text && FPDFText_CountChars(p->text) > 0;
}

void Window::toggleMarking() {
    marking = !marking;
    // text that is already selected is highlighted straight away
    if (marking && hasTextSelection()) highlightSelection();
    invalidate();
}

// one rounded bar over each selected line, stored like a highlighter stroke so saving and undo work the same
void Window::highlightSelection() {
    if (!doc || !hasTextSelection()) return;
    TextPos a = selA, z = selB;
    if (before(z, a)) std::swap(a, z);
    bool any = false;
    for (int page = a.page; page <= z.page; page++) {
        int start, count;
        if (!selectedSpan(*doc, a, z, page, start, count)) continue;
        std::vector<Rect> lines;
        for (auto& r : doc->textRects(page, start, count)) {
            if (r.x1 - r.x0 < 0.5f || r.y1 - r.y0 < 0.5f) continue;
            // a change of font splits a line into pieces: join them
            if (!lines.empty()) {
                Rect& l = lines.back();
                float height = std::min(l.y1 - l.y0, r.y1 - r.y0);
                if (std::min(l.y1, r.y1) - std::max(l.y0, r.y0) > height / 2 && r.x0 - l.x1 < height * 1.5f && l.x0 - r.x1 < height * 1.5f) {
                    l = { std::min(l.x0, r.x0), std::min(l.y0, r.y0), std::max(l.x1, r.x1), std::max(l.y1, r.y1) };
                    continue;
                }
            }
            lines.push_back(r);
        }
        for (auto& l : lines) {
            Obj o;
            o.kind = Kind::Draw;
            o.page = page;
            o.highlight = true;
            o.color = settings.highlight.color;
            o.width = l.y1 - l.y0;
            float middle = (l.y0 + l.y1) / 2, inset = std::min(o.width * 0.35f, (l.x1 - l.x0) / 2 - 0.25f);
            o.points = { { l.x0 + inset, middle }, { l.x1 - inset, middle } };
            addStroke(std::move(o));
            any = true;
        }
    }
    selA = selB = {};
    if (any) commit();
    invalidate();
}

void Window::readPress(int page, Pt at) {
    // scanned pages have no text to follow, so the highlighter is drawn by hand there
    if (marking && !hasText(page)) return startStroke(page, at);
    startTextSelection(page, at);
    if (!marking) return;
    auto follow = drag.up;
    drag.up = [this, follow, page, at](Pt p) {
        if (!doc) return;
        if (hasTextSelection()) {
            // the third click's line takes the place of the second click's word
            if (clicks == 3) for (int id : wordMarked) removeObject(id);
            size_t had = objects.size();
            highlightSelection();
            wordMarked.clear();
            if (clicks == 2) for (size_t i = had; i < objects.size(); i++) wordMarked.push_back(objects[i].id);
            return;
        }
        int id = objectAt(page, at, true);
        Obj* o = byId(id);
        if (!o || !o->highlight) return follow(p);
        removeObject(id);
        commit();
        toast(L"Highlight removed (Ctrl+Z brings it back)");
    };
}

std::wstring Window::selectedText() {
    if (!doc || !hasTextSelection()) return {};
    TextPos a = selA, b = selB;
    if (before(b, a)) std::swap(a, b);
    std::wstring all;
    for (int i = a.page; i <= b.page; i++) {
        int start, count;
        if (!selectedSpan(*doc, a, b, i, start, count)) continue;
        if (!all.empty()) all += L"\r\n";
        all += doc->textOf(i, start, count);
    }
    return all;
}

void Window::copyText() {
    std::wstring all = selectedText();
    if (all.empty() || !OpenClipboard(hwnd)) return;
    EmptyClipboard();
    if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (all.size() + 1) * sizeof(wchar_t))) {
        memcpy(GlobalLock(g), all.c_str(), (all.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(g);
        if (!SetClipboardData(CF_UNICODETEXT, g)) GlobalFree(g);
    }
    CloseClipboard();
    toast(L"Copied");
}

// links inside a document may only open web pages and mail, never files or programs
void Window::followLink(int, const std::string& url) {
    std::wstring address = wide(url), start = lower(address.substr(0, 8));
    if (start.rfind(L"http://", 0) != 0 && start.rfind(L"https://", 0) != 0 && start.rfind(L"mailto:", 0) != 0)
        return toast(L"Only web and mail links can be opened", true);
    ShellExecuteW(hwnd, L"open", address.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

/* ================= Print ================= */
void Window::print() {
    if (!doc) return;
    finishEditing();
    PRINTDLGW dialog{ sizeof dialog };
    dialog.hwndOwner = hwnd;
    dialog.Flags = PD_RETURNDC | PD_NOSELECTION | PD_USEDEVMODECOPIESANDCOLLATE;
    dialog.nMinPage = 1;
    dialog.nMaxPage = (WORD)std::min(65535, doc->count());
    dialog.nFromPage = 1;
    dialog.nToPage = dialog.nMaxPage;
    dialog.nCopies = 1;
    if (!PrintDlgW(&dialog)) return;
    HCURSOR previous = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    HDC dc = dialog.hDC;
    std::wstring error;
    Bytes edited;
    std::unique_ptr<Document> copy;
    bool need = false, ok = objects.empty() || buildPdf(*doc, objects, assets, edited, error);
    // a separate copy, because flattening for print changes the pages
    if (ok) copy = Document::open(objects.empty() ? doc->bytes() : edited, doc->password(), need, error);
    if (copy) {
        int from = 0, to = copy->count() - 1;
        if (dialog.Flags & PD_PAGENUMS) {
            from = clampTo((int)dialog.nFromPage - 1, 0, to);
            to = clampTo((int)dialog.nToPage - 1, from, to);
        }
        DOCINFOW info{ sizeof info };
        info.lpszDocName = docName.c_str();
        ok = StartDocW(dc, &info) > 0;
        for (int i = from; ok && i <= to; i++) {
            Document::Page* page = copy->page(i);
            if (!page) { ok = false; break; }
            FPDFPage_Flatten(page->page, FLAT_PRINT);     // puts filled form fields onto the page
            copy->trim(0);
            page = copy->page(i);
            if (!page || StartPage(dc) <= 0) { ok = false; break; }
            double dw = GetDeviceCaps(dc, HORZRES), dh = GetDeviceCaps(dc, VERTRES);
            double xdpi = GetDeviceCaps(dc, LOGPIXELSX), ydpi = GetDeviceCaps(dc, LOGPIXELSY);
            double pw = FPDF_GetPageWidthF(page->page) * xdpi / 72, ph = FPDF_GetPageHeightF(page->page) * ydpi / 72;
            // turn landscape pages onto portrait paper and the other way round
            bool turn = (pw > ph) != (dw > dh);
            if (turn) std::swap(pw, ph);
            double k = std::min(dw / pw, dh / ph);
            int w = (int)(pw * k), h = (int)(ph * k);
            FPDF_RenderPage(dc, page->page, (int)((dw - w) / 2), (int)((dh - h) / 2), w, h, turn ? 1 : 0, FPDF_ANNOT | FPDF_PRINTING);
            ok = EndPage(dc) > 0;
        }
        if (ok) EndDoc(dc);
        else AbortDoc(dc);
    } else ok = false;
    DeleteDC(dc);
    if (dialog.hDevMode) GlobalFree(dialog.hDevMode);
    if (dialog.hDevNames) GlobalFree(dialog.hDevNames);
    SetCursor(previous);
    toast(ok ? L"Sent to the printer" : L"Could not print" + (error.empty() ? std::wstring() : L": " + error), !ok);
}
