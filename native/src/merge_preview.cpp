// The merged result, shown beside the merge list. It is built by the same code that saves it.
#include "app.h"
#include <cmath>

// a colour for each file of the list, so that its pages can be told apart
uint32_t tagColor(int tag) {
    static const uint32_t colors[] = { 0xa4553a, 0x4f6f52, 0x3f5f86, 0x8a6a30, 0x5d6b70, 0x96586a };
    return colors[tag % (int)std::size(colors)];
}

// changes whenever the result would
std::wstring Window::previewKey() const {
    std::wstring key = std::to_wstring(hasCurrent() ? insertWhere * 100000 + (insertWhere == 2 ? afterPage : 0) : 0);
    for (auto& i : items) key += L"|" + i->path + L"," + std::to_wstring(i->rotation);
    return key;
}

void Window::buildPreview() {
    preview.built = previewKey();
    preview.drop();
    preview.doc.reset();
    preview.owners.clear();
    preview.error.clear();
    preview.enlarged = -1;
    if (items.empty()) return;
    HCURSOR previous = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    Bytes out;
    std::string password;
    if (buildMerged(out, password, preview.error)) {
        bool need = false;
        preview.doc = Document::open(std::move(out), password, need, preview.error);
    }
    if (preview.doc) {
        std::vector<int> pages;
        for (auto& i : items) pages.push_back(i->current && doc ? doc->count() : i->pages);
        preview.owners = pageOwners(pages, hasCurrent() && doc ? insertAt() : -1);
    }
    SetCursor(previous);
}

void Window::closePreview() {
    KillTimer(hwnd, TIMER_PREVIEW);
    preview = {};
}

float Window::previewOffset(int page) const {
    float y = 0;
    for (int i = 0; i < page; i++) y += preview.width * preview.doc->size(i).h / preview.doc->size(i).w + 34;
    return y;
}

void Window::goToPreviewPage(int page) {
    if (!preview.doc) return;
    preview.scroll = previewOffset(clampTo(page, 0, preview.doc->count() - 1));    // painting keeps it in range
    invalidate();
}

void Window::paintPreview(const Box& pane) {
    const Theme& p = palette();
    // built a moment later, so that dragging a file does not merge at every step
    if (preview.built != previewKey() && dragging < 0) SetTimer(hwnd, TIMER_PREVIEW, 150, nullptr);
    preview.pane = pane;
    preview.wanted.clear();
    fill(pane, p.well, 12);
    if (!preview.doc) {
        std::wstring text = preview.error.empty() ? L"Preparing the preview…" : L"No preview: " + preview.error;
        label(text, box(pane.left + 10, pane.top + 20, widthOf(pane) - 20, 24), p.muted, Align::Center, 12);
        return;
    }
    Document& d = *preview.doc;
    float width = std::min(460.0f, widthOf(pane) - 60);
    if (width != preview.width) { preview.drop(); preview.width = width; }
    auto heightAt = [&](int i) { return width * d.size(i).h / d.size(i).w; };
    float content = 18 + previewOffset(d.count());
    float view = heightOf(pane);
    preview.scroll = clampTo(preview.scroll, 0.0f, std::max(0.0f, content - view));
    // the last page that starts in the upper third, or the very last one at the end of the scroll
    preview.current = 0;
    if (preview.scroll > 0 && preview.scroll >= content - view - 1) preview.current = d.count() - 1;
    else while (preview.current + 1 < d.count() && previewOffset(preview.current + 1) <= preview.scroll + view / 3) preview.current++;

    std::set<int> visible;
    rt->PushAxisAlignedClip(pane, D2D1_ANTIALIAS_MODE_ALIASED);
    float y = pane.top + 18 - preview.scroll, x = std::floor((pane.left + pane.right - width) / 2);
    for (int i = 0; i < d.count() && y < pane.bottom; i++) {
        float h = heightAt(i);
        if (y + h + 34 > pane.top) {
            visible.insert(i);
            Box b = box(x, y, width, h);
            paintPreviewPage(i, b);
            std::wstring number = std::to_wstring(i + 1);
            float text = measure(number, 12), mid = (b.left + b.right) / 2;
            if (i < (int)preview.owners.size())
                fill(box(mid - text / 2 - 15, b.bottom + 11, 9, 9), tagColor(items[preview.owners[i]]->tag), 3);
            label(number, box(mid - text / 2, b.bottom + 6, text + 2, 18), p.muted, Align::Left, 12);
            Box clipped{ b.left, std::max(b.top, pane.top), b.right, std::min(b.bottom, pane.bottom) };
            hit(clipped, [this, i](Pt) { drag.up = [this, i](Pt) { preview.enlarged = i; }; }, L"Click to enlarge");
        }
        y += h + 34;
    }
    scrollbar({ pane.right - 13, pane.top, pane.right, pane.bottom }, content, view, preview.scroll);
    rt->PopAxisAlignedClip();
    // only what is on screen keeps its picture
    for (auto it = preview.pages.begin(); it != preview.pages.end();)
        if (!visible.count(it->first)) { release(it->second); it = preview.pages.erase(it); }
        else ++it;
    if (!preview.wanted.empty()) queueRender();
}

void Window::paintPreviewPage(int i, const Box& b) {
    const Theme& p = palette();
    fill({ b.left - 1, b.top - 1, b.right + 1, b.bottom + 1 }, p.border);
    fill(b, pagesToned() ? p.page : 0xffffff);
    auto found = preview.pages.find(i);
    if (found == preview.pages.end()) preview.wanted.push_back(i);
    else if (found->second) rt->DrawBitmap(found->second, b);
}

// the page over everything else, until clicked or Esc
void Window::paintEnlarged() {
    if (!preview.doc || preview.enlarged < 0 || preview.enlarged >= preview.doc->count()) return;
    int i = preview.enlarged;
    PageSize s = preview.doc->size(i);
    float k = std::min((W - 80) / s.w, (H - 80) / s.h), w = std::floor(s.w * k), h = std::floor(s.h * k);
    fill({ 0, 0, W, H }, palette().scrim, 0, 0.6f);
    Box b = box(std::floor((W - w) / 2), std::floor((H - h) / 2), w, h);
    fill(b, pagesToned() ? palette().page : 0xffffff);
    if (preview.large && preview.largePage == i) rt->DrawBitmap(preview.large, b);
    else {
        preview.largeSize = { w, h };
        queueRender();
    }
    hit({ 0, 0, W, H }, [this](Pt) { drag.up = [this](Pt) { preview.enlarged = -1; }; }, L"", IDC_ARROW);
}

// one page per message, like the rest of the rendering
void Window::renderPreview() {
    if (!preview.doc) return;
    auto draw = [&](int i, float width, float height) -> ID2D1Bitmap* {
        Image img;
        img.w = std::max(1, (int)(width * scale));
        img.h = std::max(1, (int)(height * scale));
        if (!preview.doc->render(i, img.w, img.h, 0, 0, img)) return nullptr;
        tonePage(*preview.doc, img, i, img.w, img.h, 0, 0);
        return upload(img);
    };
    if (preview.enlarged >= 0 && preview.enlarged < preview.doc->count() && preview.largePage != preview.enlarged) {
        release(preview.large);
        preview.largePage = preview.enlarged;
        preview.large = draw(preview.largePage, preview.largeSize.w, preview.largeSize.h);
        return invalidate();
    }
    for (int i : preview.wanted) {
        if (i >= preview.doc->count() || preview.pages.count(i)) continue;
        PageSize s = preview.doc->size(i);
        preview.pages[i] = draw(i, preview.width, preview.width * s.h / s.w);
        return invalidate();
    }
}

void MergePreview::drop() {
    for (auto& page : pages) release(page.second);
    pages.clear();
    wanted.clear();
    release(large);
    largePage = -1;
}
