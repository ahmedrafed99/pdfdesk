// The merge screen.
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
    while (std::any_of(items.begin(), items.end(), [&](auto& i) { return i->tag == item->tag; })) item->tag++;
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
    for (auto& i : items)
        if (!i->current) all += std::to_wstring(i->rotation) + L"\t" + i->path + L"\n";
    if (all.empty()) { DeleteFileW(listFile().c_str()); return; }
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

// opening Merge from a document puts it at the head of a new list; coming back to it keeps the list
void Window::startMergeFromDocument() {
    afterPage = currentPage() + 1;
    if (afterEdit.hwnd) SetWindowTextW(afterEdit.hwnd, std::to_wstring(afterPage).c_str());
    mergeState = 0;
    mergeStatus.clear();
    mergeScroll = 0;
    if (mergeFor == markKey && hasCurrent()) return;
    for (auto& i : items) release(i->thumb);
    items.clear();
    appendItem(docPath, *doc, 0);
    items[0]->current = true;
    items[0]->name = docName;
    mergeFor = markKey;
    insertWhere = 0;
    saveMergeList();
}

void Window::forgetCurrentItem() {
    mergeFor.clear();
    if (!hasCurrent()) return;
    release(items[0]->thumb);
    items.erase(items.begin());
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

int Window::insertAt() const {
    return insertWhere == 1 ? 0 : insertWhere == 2 ? clampTo(afterPage, 1, doc->count()) : doc->count();
}

// the result of the list as it stands, for saving and for the preview
bool Window::buildMerged(Bytes& out, std::string& password, std::wstring& error) {
    std::vector<Bytes> files(items.size());
    std::vector<MergeInput> inputs;
    bool into = hasCurrent() && doc;
    for (size_t i = into ? 1 : 0; i < items.size() && error.empty(); i++) {
        if (!readFile(items[i]->path, files[i])) error = items[i]->name + L" can no longer be read";
        inputs.push_back({ &files[i], items[i]->password, items[i]->rotation });
    }
    password.clear();                   // a protected current document stays protected
    bool ok = error.empty();
    if (ok && into) {
        // the open document as it looks now, with its unsaved edits
        ok = objects.empty() || buildPdf(*doc, objects, assets, files[0], error);
        const Bytes& base = objects.empty() ? doc->bytes() : files[0];
        password = doc->password();
        ok = ok && insertPdfs({ &base, password, 0 }, inputs, insertAt(), out, error);
    } else if (ok) ok = mergePdfs(inputs, out, error);
    return ok;
}

void Window::merge(bool thenEdit) {
    if (items.size() < 2) return;
    HCURSOR previous = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    Bytes out;
    std::string password;
    std::wstring error;
    bool into = hasCurrent() && doc, ok = buildMerged(out, password, error);
    SetCursor(previous);
    auto report = [this](int state, const std::wstring& text) { mergeState = state; mergeStatus = text; invalidate(); };
    if (!ok) return report(2, L"Error: " + error);
    std::wstring done = L"✓ Merged " + std::to_wstring(items.size()) + L" files (" + formatSize(out.size()) + L")";
    if (!thenEdit) {
        std::wstring name = L"merged.pdf";
        if (into) name = (endsWithPdf(docName) ? docName.substr(0, docName.size() - 4) : docName) + L" (merged).pdf";
        std::wstring path = chooseSavePath(hwnd, folderOf(items[0]->path), name);
        if (path.empty()) return;
        if (!writeFileSafe(path, out.data(), out.size())) return report(2, L"Error: the file could not be written");
        return report(1, done);
    }
    bool need = false;
    auto d = Document::open(std::move(out), password, need, error);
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

// one file in the list; "first" is the top of the first card that can be dragged
void Window::paintMergeCard(size_t i, float left, float y, float width, float first) {
    const Theme& p = palette();
    MergeItem& item = *items[i];
    Box card = box(left, y, width, 90);
    fill(card, p.bar, 12);
    fill(box(left + 2, y + 18, 4, 54), tagColor(item.tag), 2);
    stroke(card, dragging == (int)i ? p.accent : p.border, 12, dragging == (int)i ? 2.0f : 1.0f);
    if (!item.current) {
        Box handle = box(left + 8, y + 25, 28, 40);
        label(L"⠿", handle, p.muted, Align::Center, 18);
        hit(handle, [this, i, first](Pt) {
            dragging = (int)i;
            drag.move = [this, first](Pt at) {
                int head = hasCurrent() ? 1 : 0;    // the current document does not move
                if (dragging < head || (int)items.size() <= head) return;
                int to = head + clampTo((int)std::floor((at.y - first) / 100), 0, (int)items.size() - 1 - head);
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
    }

    float x = item.current ? left + 16 : left + 44;
    Box thumb = box(x, y + 12, 50, 66);
    fill(thumb, p.well, 5);
    if (!item.thumb && !item.preview.empty()) {
        Image img = item.preview;
        toneImage(img, {}, 0, 0, false);
        item.thumb = upload(img);
    }
    if (item.thumb) {
        float w = (float)item.preview.w, h = (float)item.preview.h;
        bool side = item.rotation % 180 != 0;
        float k = std::min(50 / (side ? h : w), 66 / (side ? w : h));
        D2D1_POINT_2F mid{ x + 25, y + 45 };
        rt->SetTransform(D2D1::Matrix3x2F::Rotation((float)item.rotation, mid));
        rt->DrawBitmap(item.thumb, box(mid.x - w * k / 2, mid.y - h * k / 2, w * k, h * k));
        rt->SetTransform(D2D1::Matrix3x2F::Identity());
    }
    float right = left + width, text = x + 64, end = right - (item.current ? 50 : 150);
    label(item.name, { text, y + 22, end, y + 46 }, p.text, Align::Left, 13.5f, true);
    label(formatSize(item.size) + L"  ·  " + std::to_wstring(item.pages) + (item.pages == 1 ? L" page" : L" pages"),
          { text, y + 48, end, y + 68 }, p.muted, Align::Left, 12);
    if (!item.current) {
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
        label(std::to_wstring(i + (hasCurrent() ? 0 : 1)), badge, p.onAccent, Align::Center, 12, true);
    }
    button(box(right - 38, y + 30, 28, 30), L"✕", FLAT | DANGER, [this, i] {
        if (i >= items.size()) return;
        release(items[i]->thumb);
        items.erase(items.begin() + i);
        mergeTouched = true;
        mergeState = 0;
        mergeStatus.clear();
        saveMergeList();
        invalidate();
    }, item.current ? L"Leave this document out" : L"Remove");
}

// where the added files go in the current document; returns the height used
float Window::paintInsertChoice(float left, float y, float width, float top) {
    const Theme& p = palette();
    Box panel = box(left, y, width, 116);
    fill(panel, p.bar, 12);
    stroke(panel, p.border, 12);
    label(L"Insert", box(left + 18, y + 14, 70, 26), p.text, Align::Left, 13, true);
    static const wchar_t* names[] = { L"At the end", L"At the start", L"After page" };
    auto choose = [this](int where) {
        insertWhere = where;
        mergeState = 0;
        mergeStatus.clear();
        invalidate();
    };
    for (int i = 0; i < 3; i++) {
        float row = y + 14 + i * 31.0f;
        D2D1_POINT_2F c{ left + 100, row + 13 };
        brush->SetColor(ColorF(insertWhere == i ? p.accent : p.muted));
        rt->DrawEllipse(D2D1::Ellipse(c, 7, 7), brush, 1.5f);
        if (insertWhere == i) {
            brush->SetColor(ColorF(p.on));
            rt->FillEllipse(D2D1::Ellipse(c, 4, 4), brush);
        }
        label(names[i], box(left + 116, row, 90, 26), p.text, Align::Left);
        hit(box(left + 90, row, 112, 26), [choose, i](Pt) { choose(i); });
    }
    float row = y + 14 + 2 * 31.0f;
    Box field = box(left + 208, row, 60, 26);
    makeEdit(afterEdit, ES_CENTER | ES_NUMBER);
    if (GetFocus() != afterEdit.hwnd) {
        std::wstring shown = std::to_wstring(afterPage);
        if (textIn(afterEdit) != shown) SetWindowTextW(afterEdit.hwnd, shown.c_str());
    }
    // the edit control is a real window, so it is only shown while it cannot cover the toolbar
    if (field.top >= top && field.bottom <= H) place(afterEdit, field);
    label(L"of " + std::to_wstring(doc->count()), box(field.right + 8, row, 90, 26), p.muted, Align::Left, 12);
    return 116;
}

void Window::paintMerge(float top) {
    const Theme& p = palette();
    // the list sits in the middle until there is something to preview, then makes room for it
    bool previewing = !items.empty();
    float width = previewing ? std::floor(std::min(480.0f, W * 0.46f)) : std::min(780.0f, W - 32);
    float left = previewing ? 16 : std::floor((W - width) / 2);
    bool into = hasCurrent() && doc;
    float y = top + 28 - mergeScroll, begin = y;
    rt->PushAxisAlignedClip({ 0, top, W, H }, D2D1_ANTIALIAS_MODE_ALIASED);

    auto dropZone = [&](float height, const wchar_t* title, const wchar_t* hint) {
        Box zone = box(left, y, width, height);
        bool hover = inside(zone, mouse);
        fill(zone, hover ? p.hover : p.bar, 14);
        stroke(zone, hover ? p.accent : p.border, 14, 2, true);
        float middle = y + height / 2;
        label(title, box(left, middle - 26, width, 28), p.text, Align::Center, 16, true);
        label(hint, box(left, middle + 6, width, 22), p.muted, Align::Center, 12);
        hit(zone, [this](Pt) { chooseMergeFiles(); });
        y += height + 20;
    };
    auto heading = [&](const wchar_t* text) {
        label(text, box(left + 2, y, width, 20), p.muted, Align::Left, 12, true);
        y += 28;
    };
    auto cards = [&](size_t from) {
        float first = y;
        for (size_t i = from; i < items.size(); i++, y += 100)
            if (y <= H && y + 90 >= top) paintMergeCard(i, left, y, width, first);
    };

    if (into) {
        heading(L"Current document");
        paintMergeCard(0, left, y, width, y);
        y += 110;
        if (items.size() > 1) {
            heading(L"Adding");
            cards(1);
            y += 4;
            y += paintInsertChoice(left, y, width, top) + 20;
        }
        dropZone(90, L"Drop PDF files here or click to add", L"The result is a new PDF. Your original files stay as they are.");
    } else {
        dropZone(120, L"Drop PDF files here or click to browse", L"Add two or more, then drag to reorder. Files stay on this computer.");
        cards(0);
    }
    if (!items.empty()) {
        if (!into) y += 8;
        int few = items.size() < 2 ? DISABLED : 0;
        button(box(left, y, 150, 40), L"Merge & Save", PRIMARY | few, [this] { merge(false); });
        button(box(left + 160, y, 130, 40), L"Merge & Edit", few, [this] { merge(true); });
        button(box(left + 300, y, 100, 40), L"Clear all", 0, [this] { clearMerge(); });
        y += 46;
        label(mergeStatus, box(left, y, width, 22), mergeState == 1 ? 0x16a34a : mergeState == 2 ? 0xdc2626 : p.muted, Align::Left, 12);
        y += 30;
    }
    float content = 28 + y - begin;
    float edge = previewing ? left + width + 16 : W;
    scrollbar({ edge - 13, top, edge, H }, content, H - top, mergeScroll);
    mergeScroll = clampTo(mergeScroll, 0.0f, std::max(0.0f, content - (H - top)));
    rt->PopAxisAlignedClip();
    if (previewing) paintPreview({ left + width + 20, top + 16, W - 16, H - 16 });
    else if (preview.doc) closePreview();
}
