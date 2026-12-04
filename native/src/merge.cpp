// The Merge tab.
#include "app.h"
#include <cmath>

static std::wstring listFile() { return dataDir() + L"\\merge.txt"; }

void Window::chooseMergeFiles() {
    addToMerge(chooseFiles(hwnd, L"PDF", L"*.pdf", true));
}

void Window::addToMerge(const std::vector<std::wstring>& paths) {
    std::vector<std::wstring> pdfs;
    for (auto& p : paths)
        if (endsWithPdf(p)) pdfs.push_back(p);
    addItems(std::move(pdfs), 0);
}

// one file after the other, so that each password can be asked for in turn
void Window::addItems(std::vector<std::wstring> paths, size_t next) {
    if (next >= paths.size()) return;
    std::wstring path = paths[next];
    auto bytes = std::make_shared<Bytes>();
    if (!readFile(path, *bytes)) {
        toast(L"Could not read " + fileName(path), true);
        return addItems(std::move(paths), next + 1);
    }
    loadWithPassword(bytes, fileName(path), "", [this, paths, next, path](std::unique_ptr<Document> d) {
        appendItem(path, *d, 0);
        saveMergeList();
        d.reset();
        addItems(paths, next + 1);
    }, [this, paths, next] { addItems(paths, next + 1); });
}

void Window::appendItem(const std::wstring& path, Document& d, int rotation) {
    auto item = std::make_unique<MergeItem>();
    item->path = path;
    item->name = fileName(path);
    item->password = d.password();
    item->size = d.bytes().size();
    item->pages = d.count();
    item->rotation = rotation;
    PageSize s = d.size(0);
    float k = std::min(50 / s.w, 66 / s.h) * 1.5f;
    item->preview.w = std::max(1, (int)(s.w * k));
    item->preview.h = std::max(1, (int)(s.h * k));
    if (!d.render(0, item->preview.w, item->preview.h, 0, 0, item->preview)) item->preview = {};
    items.push_back(std::move(item));
    mergeTouched = true;
    mergeState = 0;
    mergeStatus.clear();
    invalidate();
}

void Window::saveMergeList() {
    if (!mergeTouched) return;          // a window that never used the tab leaves the stored list alone
    if (items.empty()) { DeleteFileW(listFile().c_str()); return; }
    std::wstring all;
    for (auto& i : items) all += std::to_wstring(i->rotation) + L"\t" + i->path + L"\n";
    std::string bytes = utf8(all);
    writeFileSafe(listFile(), bytes.data(), bytes.size());
}

void Window::restoreMergeList() {
    Bytes data;
    if (!readFile(listFile(), data)) return;
    std::wstring all = wide(std::string(data.begin(), data.end()));
    for (size_t from = 0; from < all.size();) {
        size_t to = all.find(L'\n', from);
        if (to == std::wstring::npos) to = all.size();
        std::wstring line = all.substr(from, to - from);
        from = to + 1;
        size_t tab = line.find(L'\t');
        if (tab == std::wstring::npos) continue;
        std::wstring path = line.substr(tab + 1), error;
        Bytes bytes;
        bool need = false;
        if (!readFile(path, bytes)) continue;               // moved or deleted since
        auto d = Document::open(std::move(bytes), "", need, error);
        if (d) appendItem(path, *d, ((_wtoi(line.c_str()) % 360) + 360) % 360 / 90 * 90);
    }
}

void Window::clearMerge() {
    for (auto& i : items) release(i->thumb);
    items.clear();
    mergeTouched = true;
    mergeState = 0;
    mergeStatus.clear();
    saveMergeList();
    invalidate();
}

void Window::merge(bool thenEdit) {
    if (items.size() < 2) return;
    HCURSOR previous = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    std::vector<Bytes> files(items.size());
    std::vector<MergeInput> inputs;
    std::wstring error;
    for (size_t i = 0; i < items.size() && error.empty(); i++) {
        if (!readFile(items[i]->path, files[i])) error = items[i]->name + L" can no longer be read";
        inputs.push_back({ &files[i], items[i]->password, items[i]->rotation });
    }
    Bytes out;
    bool ok = error.empty() && mergePdfs(inputs, out, error);
    files.clear();
    SetCursor(previous);
    auto report = [this](int state, const std::wstring& text) { mergeState = state; mergeStatus = text; invalidate(); };
    if (!ok) return report(2, L"Error: " + error);
    std::wstring done = L"✓ Merged " + std::to_wstring(items.size()) + L" files (" + formatSize(out.size()) + L")";
    if (!thenEdit) {
        std::wstring path = chooseSavePath(hwnd, folderOf(items[0]->path), L"merged.pdf");
        if (path.empty()) return;
        if (!writeFileSafe(path, out.data(), out.size())) return report(2, L"Error: the file could not be written");
        return report(1, done);
    }
    bool need = false;
    auto d = Document::open(std::move(out), "", need, error);
    if (!d) return report(2, L"Error: " + error);
    report(1, done);
    // an open document is never replaced: the result gets its own window then
    Window* target = hasDocument() ? Window::create(false) : this;
    if (!target) return;
    target->setDocument(std::move(d), L"", L"merged.pdf");
    target->neverSaved = true;
    target->setMode(Mode::Edit);
    target->changed();
}

void Window::paintMerge(float top) {
    const Palette& p = palette();
    float width = std::min(780.0f, W - 32), left = std::floor((W - width) / 2);
    float content = 32 + 120 + 20 + items.size() * 100.0f + (items.empty() ? 0 : 70);
    mergeScroll = clampTo(mergeScroll, 0.0f, std::max(0.0f, content - (H - top)));
    float y = top + 28 - mergeScroll;
    rt->PushAxisAlignedClip({ 0, top, W, H }, D2D1_ANTIALIAS_MODE_ALIASED);

    Box zone = box(left, y, width, 120);
    bool hover = inside(zone, mouse);
    fill(zone, hover ? p.hover : p.bar, 14);
    stroke(zone, hover ? p.accent : p.border, 14, 2, true);
    label(L"Drop PDF files here or click to browse", box(left, y + 34, width, 28), p.text, Align::Center, 16, true);
    label(L"Add two or more, then drag to reorder. Files stay on this computer.", box(left, y + 66, width, 22), p.muted, Align::Center, 12);
    hit(zone, [this](Pt) { chooseMergeFiles(); });
    y += 140;

    float first = y;
    for (size_t i = 0; i < items.size(); i++, y += 100) {
        MergeItem& item = *items[i];
        if (y > H || y + 90 < top) continue;
        Box card = box(left, y, width, 90);
        fill(card, p.bar, 12);
        stroke(card, dragging == (int)i ? p.accent : p.border, 12, dragging == (int)i ? 2.0f : 1.0f);
        Box handle = box(left + 8, y + 25, 28, 40);
        label(L"⠿", handle, p.muted, Align::Center, 18);
        hit(handle, [this, i, first](Pt) {
            dragging = (int)i;
            drag.move = [this, first](Pt at) {
                if (dragging < 0 || items.empty()) return;
                float start = first;
                int to = clampTo((int)std::floor((at.y - start) / 100), 0, (int)items.size() - 1);
                if (to == dragging) return;
                auto moving = std::move(items[dragging]);
                items.erase(items.begin() + dragging);
                items.insert(items.begin() + to, std::move(moving));
                dragging = to;
                mergeTouched = true;
                mergeState = 0;
                mergeStatus.clear();
            };
            drag.up = [this](Pt) { dragging = -1; saveMergeList(); };
        }, L"Drag to reorder", IDC_SIZENS);

        Box thumb = box(left + 44, y + 12, 50, 66);
        fill(thumb, settings.dark ? 0x0c0c0c : 0xeeeeee, 5);
        if (!item.thumb && !item.preview.empty()) {
            Image img = item.preview;
            if (settings.dark && settings.darkPages)
                for (size_t n = 0; n < img.px.size(); n += 4) {
                    uint32_t c = shade((img.px[n + 2] << 16) | (img.px[n + 1] << 8) | img.px[n]);
                    img.px[n] = c & 255; img.px[n + 1] = (c >> 8) & 255; img.px[n + 2] = c >> 16;
                }
            item.thumb = upload(img);
        }
        if (item.thumb) {
            float w = (float)item.preview.w, h = (float)item.preview.h;
            bool side = item.rotation % 180 != 0;
            float k = std::min(50 / (side ? h : w), 66 / (side ? w : h));
            D2D1_POINT_2F mid{ left + 69, y + 45 };
            rt->SetTransform(D2D1::Matrix3x2F::Rotation((float)item.rotation, mid));
            rt->DrawBitmap(item.thumb, box(mid.x - w * k / 2, mid.y - h * k / 2, w * k, h * k));
            rt->SetTransform(D2D1::Matrix3x2F::Identity());
        }
        float right = left + width;
        label(item.name, { left + 108, y + 22, right - 150, y + 46 }, p.text, Align::Left, 13.5f, true);
        label(formatSize(item.size) + L"  ·  " + std::to_wstring(item.pages) + (item.pages == 1 ? L" page" : L" pages"),
              { left + 108, y + 48, right - 150, y + 68 }, p.muted, Align::Left, 12);
        auto turn = [this, i](int by) {
            if (i >= items.size()) return;
            items[i]->rotation = (items[i]->rotation + by + 360) % 360;
            mergeTouched = true;
            mergeState = 0;
            mergeStatus.clear();
            saveMergeList();
            invalidate();
        };
        button(box(right - 142, y + 20, 28, 28), L"↺", 0, [turn] { turn(-90); }, L"Rotate 90° left");
        button(box(right - 110, y + 20, 28, 28), L"↻", 0, [turn] { turn(90); }, L"Rotate 90° right");
        label(std::to_wstring(item.rotation) + L"°", box(right - 142, y + 52, 60, 18), p.muted, Align::Center, 11);
        Box badge = box(right - 70, y + 32, 26, 26);
        fill(badge, p.accent, 13);
        label(std::to_wstring(i + 1), badge, p.onAccent, Align::Center, 12, true);
        button(box(right - 38, y + 30, 28, 30), L"✕", FLAT | DANGER, [this, i] {
            if (i >= items.size()) return;
            release(items[i]->thumb);
            items.erase(items.begin() + i);
            mergeTouched = true;
            mergeState = 0;
            mergeStatus.clear();
            saveMergeList();
            invalidate();
        }, L"Remove");
    }
    if (!items.empty()) {
        y = first + items.size() * 100.0f + 8;
        int few = items.size() < 2 ? DISABLED : 0;
        button(box(left, y, 150, 40), L"Merge & Save", PRIMARY | few, [this] { merge(false); });
        button(box(left + 160, y, 130, 40), L"Merge & Edit", few, [this] { merge(true); });
        button(box(left + 300, y, 100, 40), L"Clear all", 0, [this] { clearMerge(); });
        label(mergeStatus, box(left + 410, y, width - 410, 40), mergeState == 1 ? 0x16a34a : mergeState == 2 ? 0xdc2626 : p.muted, Align::Right, 12);
    }
    scrollbar({ W - 13, top, W, H }, content, H - top, mergeScroll);
    rt->PopAxisAlignedClip();
}
