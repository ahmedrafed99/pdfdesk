// The home screen: the main jobs, the document that is open, and recent files. An open document stays open behind it.
#include "app.h"
#include <cmath>

constexpr float TILE_H = 84, COVER_W = 132, COVER_H = 176, CARD_W = COVER_W + 16, CARD_H = COVER_H + 58, GAP = 14;

// remembers the document just opened, with a picture of its first page for the list
void Window::noteOpened() {
    for (auto& c : covers) release(c.second);
    covers.clear();
    if (docPath.empty()) return;
    addRecent(docPath, currentPage() + 1, doc->count());
    // a protected document leaves no readable picture of itself on disk
    if (!doc->password().empty()) return;
    PageSize s = doc->size(0);
    float k = std::min(COVER_W * 2 / s.w, COVER_H * 2 / s.h);
    Image img;
    img.w = std::max(1, (int)(s.w * k));
    img.h = std::max(1, (int)(s.h * k));
    Bytes png;
    if (doc->render(0, img.w, img.h, 0, 0, img) && encodeImage(img, false, png)) writeFileSafe(coverFile(docPath), png.data(), png.size());
}

void Window::paintCover(const std::wstring& path, const Box& area) {
    const Theme& p = palette();
    auto cached = covers.find(path);
    if (cached == covers.end()) {
        Bytes data;
        Image img;
        ID2D1Bitmap* bitmap = nullptr;
        if (readFile(coverFile(path), data) && decodeImage(data, img, 600)) {
            toneImage(img, {}, 0, 0, false);
            bitmap = upload(img);
        }
        cached = covers.emplace(path, bitmap).first;
    }
    if (ID2D1Bitmap* bitmap = cached->second) {
        D2D1_SIZE_F size = bitmap->GetSize();
        float k = std::min(widthOf(area) / size.width, heightOf(area) / size.height);
        Box b = box((area.left + area.right - size.width * k) / 2, area.bottom - size.height * k, size.width * k, size.height * k);
        rt->DrawBitmap(bitmap, b);
        stroke(b, p.border);
    } else {
        fill(area, p.well, 6);
        label(L"PDF", area, p.muted, Align::Center, 13, true);
    }
}

// the window that already has the file, this one, or a new one: an open document is never replaced
void Window::openRecent(const std::wstring& path) {
    for (Window* w : all)
        if (w->doc && lower(w->docPath) == lower(path)) {
            w->setMode(Mode::View);
            w->focus();
            return;
        }
    if (!hasDocument()) openDocument(path);
    else openPath(path);
}

void Window::paintHome() {
    const Theme& p = palette();
    const float width = std::min(960.0f, W - 48), left = std::floor((W - width) / 2);
    float y = BAR + 26 - homeScroll;
    const float begin = y;
    rt->PushAxisAlignedClip({ 0, BAR, W, H }, D2D1_ANTIALIAS_MODE_ALIASED);

    auto card = [&](const Box& b, std::function<void()> action, const std::wstring& tipText) {
        bool hover = inside(b, mouse);
        fill(b, hover ? p.hover : p.bar, 12);
        stroke(b, hover ? p.edge : p.border, 12);
        onClick(b, std::move(action), tipText);
    };
    auto heading = [&](const std::wstring& text) {
        label(text, box(left + 2, y, width, 22), p.muted, Align::Left, 12, true);
        y += 30;
    };

    struct Job { Icon icon; const wchar_t* name; const wchar_t* hint; std::function<void()> action; };
    const Job jobs[] = {
        { Icon::Pages, L"Open a PDF", L"Or drop one anywhere here", [this] { chooseAndOpen(); } },
        { Icon::Copy, L"Merge PDFs", L"Join several into one", [this] { setMode(Mode::Merge); } },
        { Icon::Sign, L"Signatures", L"Your saved signatures", [this] { openSignatures(); } },
        { Icon::Text, L"Typewriter", L"Write a new page", [this] { chooseTypewriter(); } },
    };
    const float tile = (width - (std::size(jobs) - 1) * GAP) / std::size(jobs);
    float x = left;
    for (const Job& job : jobs) {
        Box b = box(x, y, tile, TILE_H);
        card(b, job.action, L"");
        paintIcon(job.icon, box(x + 14, y, 30, TILE_H), p.text);
        label(job.name, box(x + 56, y + 18, tile - 66, 24), p.text, Align::Left, 14, true);
        label(job.hint, box(x + 56, y + 44, tile - 66, 22), p.muted, Align::Left, 12);
        x += tile + GAP;
    }
    y += TILE_H + 28;

    if (doc) {
        heading(L"Continue reading");
        Box b = box(left, y, width, 112);
        card(b, [this] { setMode(Mode::View); }, L"Back to the document (Esc)");
        if (!docPath.empty()) paintCover(docPath, box(left + 14, y + 12, 66, 88));
        float text = left + 96, end = b.right - 20;
        label((dirty() ? L"• " : L"") + docName, { text, y + 28, end, y + 54 }, p.text, Align::Left, 15, true);
        std::wstring place = L"Page " + std::to_wstring(currentPage() + 1) + L" of " + std::to_wstring(doc->count());
        label(dirty() ? place + L"  ·  not saved yet" : place, { text, y + 58, end, y + 80 }, p.muted, Align::Left, 12);
        y += 112 + 28;
    }

    std::vector<Recent> shown;
    for (const Recent& f : recentFiles())
        if (!(doc && lower(f.path) == lower(docPath)) && fileExists(f.path)) shown.push_back(f);
    if (loading) heading(L"Opening…");
    else if (!shown.empty()) heading(L"Recent");
    else if (!doc) label(L"Your files and signatures stay on this computer. Nothing is uploaded.", box(left, y, width, 24), p.muted);

    const int columns = std::max(1, (int)((width + GAP) / (CARD_W + GAP)));
    for (size_t i = 0; i < shown.size(); i++) {
        const Recent& f = shown[i];
        Box b = box(left + (i % columns) * (CARD_W + GAP), y + (i / columns) * (CARD_H + GAP), CARD_W, CARD_H);
        card(b, [this, path = f.path] { openRecent(path); }, f.path);
        paintCover(f.path, box(b.left + 8, b.top + 8, COVER_W, COVER_H));
        label(fileName(f.path), box(b.left + 8, b.top + COVER_H + 12, COVER_W, 20), p.text, Align::Left, 12);
        label(L"Page " + std::to_wstring(f.page) + L" of " + std::to_wstring(f.count),
              box(b.left + 8, b.top + COVER_H + 32, COVER_W, 18), p.muted, Align::Left, 11);
        if (inside(b, mouse)) {
            Box remove = box(b.right - 30, b.top + 6, 24, 24);
            button(remove, L"✕", SMALL, [this, path = f.path] { forgetRecent(path); invalidate(); }, L"Remove from this list");
        }
    }
    if (!shown.empty()) y += ((shown.size() + columns - 1) / columns) * (CARD_H + GAP);

    const float content = y + 24 - begin + 26;
    scrollbar({ W - 13, BAR, W, H }, content, H - BAR, homeScroll);
    homeScroll = clampTo(homeScroll, 0.0f, std::max(0.0f, content - (H - BAR)));
    rt->PopAxisAlignedClip();
}
