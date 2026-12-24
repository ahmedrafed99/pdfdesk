// The pages: layout, rendering, and adding text, drawings and images on top of them.
#include "app.h"
#include <d2d1_1.h>
#include <shellapi.h>
#include <cmath>
#include <cwctype>

constexpr float GAP = 18, TOP = 22, BOTTOM = 80;

/* ================= Opening and closing ================= */
void Window::openDocument(const std::wstring& path) {
    if (loading) return;
    auto bytes = std::make_shared<Bytes>();
    std::wstring name = fileName(path);
    if (!readFile(path, *bytes)) return toast(L"Could not read " + name, true);
    loading = true;
    loadWithPassword(bytes, name, "", [this, path, name](std::unique_ptr<Document> d) {
        loading = false;
        setDocument(std::move(d), path, name);
    }, [this] { loading = false; });
}

void Window::setDocument(std::unique_ptr<Document> d, const std::wstring& path, const std::wstring& name) {
    closeDocument();
    doc = std::move(d);
    // what was added and saved before can be changed or removed again
    objects = doc->liftMarks(assets);
    for (auto& o : objects) o.id = nextId++;
    committed = saved = objects;
    docPath = path;
    docName = name;
    offsets.assign(doc->count() + 1, 0);
    for (int i = 0; i < doc->count(); i++) offsets[i + 1] = offsets[i] + doc->size(i).h;
    if (mode == Mode::Type) leaveTyping();
    mode = Mode::View;
    tool = Tool::Select;                   // a document opens for reading
    menuOpen = false;
    fit = true;
    scrollX = scrollY = 0;
    RECT r;
    GetClientRect(hwnd, &r);
    W = r.right / scale;
    H = r.bottom / scale;
    view = viewArea();
    zoom = fitZoom();
    readerOpened();
    if (!path.empty()) rememberLast(path);
    noteOpened();
    updateTitle();
    invalidate();
}

void Window::closeDocument() {
    if (!doc) return;
    editing = selected = 0;
    menuOpen = false;
    picker = {};
    dropSession();
    savePlace(markKey);
    forgetCurrentItem();
    readerClosed();
    dropTiles();
    for (auto& a : assetBitmaps) release(a.second);
    assetBitmaps.clear();
    doc.reset();
    docPath.clear();
    docName.clear();
    objects.clear();
    committed.clear();
    saved.clear();
    undoStack.clear();
    redoStack.clear();
    assets.clear();
    fresh.clear();
    stroking = {};
    neverSaved = false;
    nextId = 1;
    scrollX = scrollY = 0;
    updateTitle();
    invalidate();
}

void Window::chooseAndOpen() {
    auto files = chooseFiles(hwnd, L"PDF", L"*.pdf", true);
    for (auto& f : files) {
        if (!hasDocument()) openDocument(f);
        else openPath(f);
    }
}

void Window::updateTitle() {
    std::wstring title = doc ? (dirty() ? L"• " : L"") + docName + L" - " APP_NAME : L"" APP_NAME;
    SetWindowTextW(hwnd, title.c_str());
}

/* ================= Edits and undo ================= */
Obj* Window::byId(int id) {
    if (id)
        for (auto& o : objects)
            if (o.id == id) return &o;
    return nullptr;
}

void Window::changed() {
    updateTitle();
    scheduleAutosave();
    invalidate();
}

void Window::commit() {
    if (objects == committed) return;
    undoStack.push_back(std::move(committed));
    if (undoStack.size() > 100) undoStack.erase(undoStack.begin());
    redoStack.clear();
    committed = objects;
    changed();
}

void Window::undo(bool redo) {
    finishEditing();
    auto& from = redo ? redoStack : undoStack;
    auto& to = redo ? undoStack : redoStack;
    if (from.empty()) return;
    to.push_back(committed);
    committed = std::move(from.back());
    from.pop_back();
    objects = committed;
    if (!byId(selected)) selected = 0;
    changed();
}

void Window::select(int id) {
    selected = id;
    invalidate();
}

void Window::removeObject(int id) {
    objects.erase(std::remove_if(objects.begin(), objects.end(), [id](const Obj& o) { return o.id == id; }), objects.end());
    if (selected == id) selected = 0;
}

void Window::deleteSelected() {
    if (!selected) return;
    int id = selected;
    finishEditing();
    removeObject(id);
    commit();
    invalidate();
}

void Window::duplicate() {
    finishEditing();
    Obj* o = byId(selected);
    if (!o) return;
    Obj copy = *o;
    copy.id = nextId++;
    copy.x += 14;
    copy.y += 14;
    objects.push_back(copy);
    select(copy.id);
    commit();
}

void Window::setTool(Tool t) {
    finishEditing();
    forgetFresh();
    tool = t;
    if (tool != Tool::Select) { selected = 0; selA = selB = {}; }
    stroking = {};
    invalidate();
}

void Window::applyStyle(const std::function<void(Style&)>& defaults, const std::function<void(Obj&)>& object, bool final) {
    const std::vector<int> ids = barTargets();
    Obj* o = ids.empty() ? nullptr : byId(ids.front());
    Style* d = nullptr;
    if (o) d = o->kind == Kind::Text ? &settings.text : o->kind == Kind::Draw ? (o->highlight ? &settings.highlight : &settings.draw) : nullptr;
    else d = tool == Tool::Text ? &settings.text : tool == Tool::Draw ? &settings.draw : tool == Tool::Highlight ? &settings.highlight : nullptr;
    if (d) defaults(*d);
    if (o && o->kind != Kind::Image) {
        for (int id : ids) object(*byId(id));
        if (final && !editing) commit();
        else changed();
    }
    if (final) saveSettings();
    invalidate();
}

/* ================= Layout ================= */
float Window::pageTop(int i) const { return view.top + TOP + (float)(offsets[i] * zoom) + i * GAP - scrollY; }

float Window::contentW() const { return std::max(widthOf(view), doc->widest() * zoom + 32); }
float Window::contentH() const { return TOP + (float)(offsets.back() * zoom) + (doc->count() - 1) * GAP + BOTTOM; }

Box Window::pageBox(int i) const {
    PageSize s = doc->size(i);
    float x = std::floor(view.left + std::max(16.0f, (contentW() - s.w * zoom) / 2) - scrollX);
    return box(x, std::floor(pageTop(i)), s.w * zoom, s.h * zoom);
}

void Window::clampScroll() {
    if (!doc) return;
    scrollX = clampTo(scrollX, 0.0f, std::max(0.0f, contentW() - widthOf(view)));
    scrollY = clampTo(scrollY, 0.0f, std::max(0.0f, contentH() - heightOf(view)));
}

// the first page that reaches below the given window height
static int firstPageBelow(int count, const std::function<float(int)>& bottomOf, float y) {
    int lo = 0, hi = count - 1;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (bottomOf(mid) < y) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

int Window::currentPage() const {
    if (!doc) return 0;
    int best = 0;
    float most = -1e9f;
    int i = firstPageBelow(doc->count(), [this](int n) { return pageTop(n) + doc->size(n).h * zoom; }, view.top);
    for (; i < doc->count() && pageTop(i) < view.bottom; i++) {
        float shown = std::min(pageTop(i) + doc->size(i).h * zoom, view.bottom) - std::max(pageTop(i), view.top);
        if (shown > most) { most = shown; best = i; }
    }
    return best;
}

int Window::pageAt(Pt p) const {
    if (!doc || !inside(view, p)) return -1;
    int i = firstPageBelow(doc->count(), [this](int n) { return pageTop(n) + doc->size(n).h * zoom; }, p.y);
    return inside(pageBox(i), p) ? i : -1;
}

Pt Window::toPage(int i, Pt p) const {
    Box b = pageBox(i);
    return { (p.x - b.left) / zoom, (p.y - b.top) / zoom };
}

float Window::fitZoom() const {
    return doc ? clampTo((widthOf(view) - 44) / doc->widest(), 0.25f, 1.6f) : 1;
}

void Window::setZoom(float z, bool toFit, const Pt* around) {
    if (!doc) return;
    Pt at = around && inside(view, *around) ? *around : Pt{ (view.left + view.right) / 2, (view.top + view.bottom) / 2 };
    int i = firstPageBelow(doc->count(), [this](int n) { return pageTop(n) + doc->size(n).h * zoom; }, at.y);
    Pt on = toPage(i, at);
    fit = toFit;
    zoom = toFit ? fitZoom() : clampTo(z, 0.25f, 4.0f);
    Box b = pageBox(i);
    scrollX += b.left + on.x * zoom - at.x;
    scrollY += b.top + on.y * zoom - at.y;
    clampScroll();
    invalidate();
}

void Window::goToPage(int i) {
    if (!doc) return;
    i = clampTo(i, 0, doc->count() - 1);
    scrollY += pageTop(i) - view.top - 10;
    clampScroll();
    invalidate();
}

void Window::scrollBy(float dx, float dy) {
    scrollX += dx;
    scrollY += dy;
    clampScroll();
    invalidate();
}

/* ================= Rendering ================= */
// turns a rendered piece of a page, starting at (x, y) of its pageW x pageH image, into this theme's page
void Window::tonePage(Document& d, Image& img, int page, int pageW, int pageH, int x, int y) {
    PageSize s = d.size(page);
    std::vector<RECT> pictures;
    for (const Rect& r : d.pictures(page))
        pictures.push_back({ std::lround(r.x0 * pageW / s.w), std::lround(r.y0 * pageH / s.h),
                             std::lround(r.x1 * pageW / s.w), std::lround(r.y1 * pageH / s.h) });
    toneImage(img, pictures, x, y, true);
}

// what follows is drawn as pencil on the given page: only the tooth of the paper takes the graphite
bool Window::beginPencil(const Box& page) {
    if (!toothBrush) {
        Image tooth = pencilTooth();
        Com<ID2D1Bitmap> bitmap;
        bitmap.p = upload(tooth);
        if (bitmap) rt->CreateBitmapBrush(bitmap, D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP,
                                          D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR), &toothBrush);
    }
    if (!pencilLayer) rt->CreateLayer(&pencilLayer);
    if (!toothBrush || !pencilLayer) return false;
    // one dot of tooth for each dot of the screen, moving with the page
    toothBrush->SetTransform(D2D1::Matrix3x2F::Scale(1 / scale, 1 / scale) * D2D1::Matrix3x2F::Translation(page.left, page.top));
    rt->PushLayer(D2D1::LayerParameters(page, nullptr, D2D1_ANTIALIAS_MODE_ALIASED, D2D1::IdentityMatrix(), 1.0f, toothBrush), pencilLayer);
    return true;
}

// added things whose middle lies on a picture sit on its light colours, so they are not darkened either
bool Window::onPicture(const Obj& o) {
    if (o.page < 0) return false;
    Pt middle;
    if (o.id < 0) {
        if (o.points.empty()) return false;
        middle = o.points[o.points.size() / 2];
    } else {
        Box b = objectBox(o);
        middle = { (b.left + b.right) / 2, (b.top + b.bottom) / 2 };
    }
    for (const Rect& r : doc->pictures(o.page))
        if (middle.x >= r.x0 && middle.x < r.x1 && middle.y >= r.y0 && middle.y < r.y1) return true;
    return false;
}

ID2D1Bitmap* Window::upload(const Image& img) {
    return rt ? uploadBitmap(rt, img) : nullptr;
}

ID2D1Bitmap* Window::assetBitmap(int id) {
    auto cached = assetBitmaps.find(id);
    if (cached != assetBitmaps.end()) return cached->second;
    auto asset = assets.find(id);
    if (asset == assets.end()) return nullptr;
    Image img;
    if (!decodeImage(asset->second.file, img, 2400)) return nullptr;
    // photos stay as they are; ink on a transparent ground, such as a signature, has to follow the page
    bool opaque = true;
    for (size_t i = 3; opaque && i < img.px.size(); i += 4) opaque = img.px[i] == 255;
    if (!opaque && pagesInverted()) toneImage(img, {}, 0, 0, false);      // on light pages it keeps its own colour
    return assetBitmaps[id] = upload(img);
}

void Window::dropTiles() {
    for (auto& t : tiles) release(t.second.bitmap);
    tiles.clear();
}

// true when nothing has to be rendered for page i; otherwise `need` is the visible part in device pixels
bool Window::tileCovers(int i, RECT& need) const {
    Box b = pageBox(i);
    float s = zoom * scale;
    int pw = std::max(1, (int)std::lround(doc->size(i).w * s)), ph = std::max(1, (int)std::lround(doc->size(i).h * s));
    need.left = clampTo((int)std::floor((view.left - b.left) * scale), 0, pw);
    need.top = clampTo((int)std::floor((view.top - b.top) * scale), 0, ph);
    need.right = clampTo((int)std::ceil((view.right - b.left) * scale), 0, pw);
    need.bottom = clampTo((int)std::ceil((view.bottom - b.top) * scale), 0, ph);
    if (need.right <= need.left || need.bottom <= need.top) return true;
    auto it = tiles.find(i);
    if (it == tiles.end()) return false;
    const Tile& t = it->second;
    return t.scale == s && t.x <= need.left && t.y <= need.top
        && t.x + t.w >= need.right && t.y + t.h >= need.bottom;
}

// one piece per message, so scrolling and typing stay responsive
void Window::renderOne() {
    renderQueued = false;
    if (!rt) return;
    if (mode == Mode::Merge) return renderPreview();
    if (!viewing()) return;
    int i = firstPageBelow(doc->count(), [this](int n) { return pageTop(n) + doc->size(n).h * zoom; }, view.top);
    for (; i < doc->count() && pageTop(i) < view.bottom; i++) {
        RECT need;
        if (tileCovers(i, need)) continue;
        float s = zoom * scale;
        int pw = std::max(1, (int)std::lround(doc->size(i).w * s)), ph = std::max(1, (int)std::lround(doc->size(i).h * s));
        // only the part on screen and a margin, so memory does not grow with the zoom level
        int x0 = std::max(0L, need.left - 80), y0 = std::max(0L, need.top - 300);
        int x1 = std::min<long>(pw, need.right + 80), y1 = std::min<long>(ph, need.bottom + 300);
        Image img;
        img.w = x1 - x0;
        img.h = y1 - y0;
        Tile& t = tiles[i];
        release(t.bitmap);
        if (doc->render(i, pw, ph, x0, y0, img)) {
            tonePage(*doc, img, i, pw, ph, x0, y0);
            t = { upload(img), s, x0, y0, img.w, img.h };
        } else t = { nullptr, s, x0, y0, img.w, img.h };
        invalidate();
        return;
    }
    renderThumb();
}

void Window::queueRender() {
    if (renderQueued) return;
    renderQueued = true;
    PostMessageW(hwnd, WM_APP_RENDER, 0, 0);
}

void Window::paintPages() {
    const Theme& p = palette();
    clampScroll();
    hit(view, [this](Pt at) { pagePress(at); }, L"", nullptr);
    rt->PushAxisAlignedClip(view, D2D1_ANTIALIAS_MODE_ALIASED);
    bool missing = false;
    std::set<int> visible;
    // during a highlighter swipe the pages show what letting go would leave, in the very colour
    std::vector<Obj> swiped;
    if (drag.marking && hasTextSelection()) {
        swiped = objects;
        markLines(swiped, selectedLines(), settings.highlight.color, false);
    }
    const std::vector<Obj>& shown = swiped.empty() ? objects : swiped;
    int i = firstPageBelow(doc->count(), [this](int n) { return pageTop(n) + doc->size(n).h * zoom; }, view.top);
    for (; i < doc->count() && pageTop(i) < view.bottom; i++) {
        visible.insert(i);
        Box b = pageBox(i);
        fill({ b.left - 1, b.top - 1, b.right + 1, b.bottom + 1 }, p.border);
        fill(b, pagesToned() ? p.page : 0xffffff);
        auto t = tiles.find(i);
        if (t != tiles.end() && t->second.bitmap) {
            const Tile& tile = t->second;
            float k = zoom / tile.scale;
            rt->DrawBitmap(tile.bitmap, box(b.left + tile.x * k, b.top + tile.y * k, tile.w * k, tile.h * k), 1.0f,
                           D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        }
        RECT need;
        if (!tileCovers(i, need)) missing = true;
        // paper bends into the binding: a soft shade down the left edge
        if (settings.theme == THEME_PAPER) {
            gradient({ b.left, b.top, b.left + widthOf(b) * 0.07f, b.bottom },
                     { { 0, ColorF(0x6b4e1e, 0.11f) }, { 1, ColorF(0x6b4e1e, 0.0f) } }, false);
        }
        paintHighlights(i, b);
        rt->PushAxisAlignedClip(b, D2D1_ANTIALIAS_MODE_ALIASED);
        // in the pencil theme each run of writing shares one layer of graphite
        bool pencil = false;
        auto draw = [&](const Obj& o) {
            // highlights are not pencil, and text stays crisp while it is being typed
            bool graphite = pencilTheme() && pagesToned() && !(o.kind == Kind::Draw && o.highlight) && o.id != editing;
            if (graphite != pencil) {
                if (pencil) rt->PopLayer();
                pencil = graphite && beginPencil(b);
            }
            paintObject(o, b);
        };
        for (const Obj& o : shown)
            if (o.page == i) draw(o);
        if (!stroking.points.empty() && stroking.page == i) draw(stroking);
        if (pencil) rt->PopLayer();
        rt->PopAxisAlignedClip();

        // selection outline and resize handle
        Obj* s = byId(selected);
        if (s && s->page == i) {
            Box o = objectBox(*s);
            Box r{ b.left + o.left * zoom - 2, b.top + o.top * zoom - 2, b.left + o.right * zoom + 2, b.top + o.bottom * zoom + 2 };
            uint32_t accent = p.dark ? 0x9a9a9a : p.on;
            selectionOutline(r);
            D2D1_POINT_2F corner{ r.right - 2, r.bottom - 2 };
            brush->SetColor(ColorF(p.dark ? 0x000000 : 0xffffff));
            rt->FillEllipse(D2D1::Ellipse(corner, 7, 7), brush);
            brush->SetColor(ColorF(accent));
            rt->DrawEllipse(D2D1::Ellipse(corner, 7, 7), brush, 2);
        }
        // bookmark ribbon
        bool on = marked(i), over = inside(b, mouse);
        if (on || over) {
            Box r = box(b.right - 34, b.top, 20, 30);
            if (r.bottom > view.top) {
                // a ribbon with a notch cut into its lower end
                Com<ID2D1PathGeometry> shape;
                Com<ID2D1GeometrySink> sink;
                if (SUCCEEDED(d2dFactory()->CreatePathGeometry(&shape)) && SUCCEEDED(shape->Open(&sink))) {
                    sink->BeginFigure({ r.left, r.top }, D2D1_FIGURE_BEGIN_FILLED);
                    D2D1_POINT_2F outline[] = { { r.right, r.top }, { r.right, r.bottom }, { r.left + 10, r.bottom - 7 }, { r.left, r.bottom } };
                    sink->AddLines(outline, 4);
                    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    sink->Close();
                    brush->SetColor(ColorF(on ? 0xe5484d : p.muted, on ? 1.0f : inside(r, mouse) ? 0.7f : 0.35f));
                    rt->FillGeometry(shape, brush);
                }
                if (r.top >= view.top - 20) hit({ r.left, std::max(r.top, view.top), r.right, r.bottom },
                    [this, i](Pt) { toggleMark(i); }, on ? L"Remove bookmark" : L"Bookmark this page");
            }
        }
    }
    rt->PopAxisAlignedClip();
    for (auto it = tiles.begin(); it != tiles.end();)
        if (!visible.count(it->first)) { release(it->second.bitmap); it = tiles.erase(it); }
        else ++it;

    scrollbar({ view.right - 13, view.top, view.right, view.bottom }, contentH(), heightOf(view), scrollY);
    scrollbar({ view.left, view.bottom - 13, view.right - 13, view.bottom }, contentW(), widthOf(view), scrollX);
    if ((missing || (settings.side && !wantedThumbs.empty())) && !renderQueued) {
        renderQueued = true;
        PostMessageW(hwnd, WM_APP_RENDER, 0, 0);
    }
    if (settings.side && !renderQueued) {
        // the sidebar is painted after this, so ask once more in case it wants thumbnails
        renderQueued = true;
        PostMessageW(hwnd, WM_APP_RENDER, 0, 0);
    }
}

void Window::selectionOutline(const Box& b) {
    const Theme& p = palette();
    stroke(b, p.dark ? 0x9a9a9a : p.on, 0, 1.5f, true);
}

void Window::paintObject(const Obj& o, const Box& page) {
    D2D1_MATRIX_3X2_F previous;
    rt->GetTransform(&previous);
    rt->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom) * D2D1::Matrix3x2F::Translation(page.left, page.top));
    if (o.kind == Kind::Image) {
        if (ID2D1Bitmap* b = assetBitmap(o.asset)) rt->DrawBitmap(b, box(o.x, o.y, o.w, o.h), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    } else if (o.kind == Kind::Text) {
        Com<IDWriteTextLayout> layout;
        layout.p = textLayout(o.text, o.font, o.size, o.bold);
        if (layout) {
            brush->SetColor(ColorF(pagesInverted() && onPicture(o) ? o.color : inkColor(o.color)));
            rt->DrawTextLayout({ o.x, o.y }, layout, brush, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
            if (o.id == editing) paintCaret(o, layout, page);
        }
    } else if (!o.points.empty()) {
        static ID2D1StrokeStyle* round = [] {
            ID2D1StrokeStyle* s = nullptr;
            auto p = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
            d2dFactory()->CreateStrokeStyle(p, nullptr, 0, &s);
            return s;
        }();
        Com<ID2D1PathGeometry> path;
        Com<ID2D1GeometrySink> sink;
        if (SUCCEEDED(d2dFactory()->CreatePathGeometry(&path)) && SUCCEEDED(path->Open(&sink))) {
            Pt start;
            std::vector<Curve> curves;
            smoothPath(o.id < 0 ? o.points : placedPoints(o), start, curves);
            sink->BeginFigure({ start.x, start.y }, D2D1_FIGURE_BEGIN_HOLLOW);
            for (auto& c : curves) sink->AddBezier(D2D1::BezierSegment({ c.c1.x, c.c1.y }, { c.c2.x, c.c2.y }, { c.end.x, c.end.y }));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            // on dark pages a highlight keeps its own colour, faint enough for the text to show through
            bool light = !pagesInverted() || onPicture(o);
            float width = o.id < 0 ? o.width : drawnWidth(o);
            if (o.highlight) {
                // a highlighter keeps its colour in every theme. On light paper it only darkens, as ink would, so
                // the letters under it stay as black as they were
                Com<ID2D1DeviceContext> dc;
                if (light && SUCCEEDED(rt->QueryInterface(__uuidof(ID2D1DeviceContext), reinterpret_cast<void**>(&dc)))) {
                    dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_MIN);
                    brush->SetColor(ColorF(blend(pagesToned() ? palette().page : 0xffffff, o.color, 115)));
                } else brush->SetColor(ColorF(o.color, light ? 0.45f : 0.3f));
                rt->DrawGeometry(path, brush, width, round);
                if (dc) dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
            } else if (pencilTheme() && pagesToned()) {
                // a firm line with two faint ones beside it gives the soft edge of graphite
                brush->SetColor(ColorF(inkColor(o.color), 0.88f));
                rt->DrawGeometry(path, brush, width * 1.35f, round);
                brush->SetColor(ColorF(inkColor(o.color), 0.45f));
                D2D1_MATRIX_3X2_F placed;
                rt->GetTransform(&placed);
                for (float side : { -0.38f, 0.38f }) {
                    rt->SetTransform(D2D1::Matrix3x2F::Translation(side * width, -side * width * 0.6f) * *D2D1::Matrix3x2F::ReinterpretBaseType(&placed));
                    rt->DrawGeometry(path, brush, width * 0.7f, round);
                }
            } else {
                brush->SetColor(ColorF(pagesInverted() && light ? o.color : inkColor(o.color)));
                rt->DrawGeometry(path, brush, width, round);
            }
        }
    }
    rt->SetTransform(previous);
}

/* ================= Pointer ================= */
Box Window::objectBox(const Obj& o) const {
    if (o.kind != Kind::Text) return box(o.x, o.y, o.w, o.h);
    float w, h;
    textBox(o, w, h);
    return box(o.x, o.y, w, h);
}

static float distanceToSegment(Pt p, Pt a, Pt b) {
    float dx = b.x - a.x, dy = b.y - a.y, len = dx * dx + dy * dy;
    float t = len ? clampTo(((p.x - a.x) * dx + (p.y - a.y) * dy) / len, 0.0f, 1.0f) : 0;
    return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}

int Window::objectAt(int page, Pt p, bool drawingsOnly) {
    for (auto it = objects.rbegin(); it != objects.rend(); ++it) {
        const Obj& o = *it;
        if (o.page != page || (drawingsOnly && o.kind != Kind::Draw)) continue;
        if (o.kind != Kind::Draw) {
            if (inside(objectBox(o), p)) return o.id;
            continue;
        }
        auto pts = placedPoints(o);
        float reach = std::max(o.width / 2, 6 / zoom);
        for (size_t i = 0; i < pts.size(); i++)
            if (distanceToSegment(p, pts[i], pts[i + 1 < pts.size() ? i + 1 : i]) <= reach) return o.id;
        if (o.id == selected && inside(objectBox(o), p)) return o.id;
    }
    return 0;
}

void Window::pagePress(Pt p) {
    forgetFresh();
    int page = pageAt(p);
    if (page < 0) {
        finishEditing();
        selA = selB = {};
        return select(0);
    }
    Pt q = toPage(page, p);
    if (Obj* s = byId(selected)) {
        Box b = objectBox(*s);
        if (s->page == page && std::hypot(q.x - b.right, q.y - b.bottom) * zoom <= 11) {
            finishEditing();
            return startResize(page, q);
        }
    }
    int under = objectAt(page, q);
    if (editing && under == editing) {
        Obj* o = byId(editing);
        caret = caretFromPoint(*o, q);
        if (GetKeyState(VK_SHIFT) >= 0) anchor = caret;
        int id = editing;
        drag.move = [this, page, id](Pt at) { if (Obj* t = byId(id)) caret = caretFromPoint(*t, toPage(page, at)); };
        drag.up = [](Pt) {};
        return;
    }
    if (tool == Tool::Draw) { finishEditing(); return startStroke(page, q); }
    if (tool == Tool::Highlight) { finishEditing(); return markPress(page, q); }
    if (tool == Tool::Erase) return startErase(p);
    if (tool == Tool::Text) {
        Obj* o = byId(under);
        if (o && o->kind == Kind::Text) {
            startEditing(under);
            caret = anchor = caretFromPoint(*byId(under), q);
            return;
        }
        if (editing) return finishEditing();
        const Style& s = settings.text;
        Obj t;
        t.id = nextId++;
        t.kind = Kind::Text;
        t.page = page;
        t.x = q.x;
        t.y = q.y - s.size * LINE / 2;
        t.color = s.color;
        t.font = s.font;
        t.size = s.size;
        t.bold = s.bold;
        objects.push_back(t);
        return startEditing(t.id);
    }
    finishEditing();
    under = objectAt(page, q);
    Obj* o = byId(under);
    bool overMark = o && o->highlight && overText(page, q);
    if (o && !overMark) {
        selA = selB = {};
        select(under);
        return startMove(page, q, under);
    }
    select(0);
    startTextSelection(page, q);
    if (!overMark) return;
    // dragging selects the text under a highlight; a plain click selects the highlight itself
    auto follow = drag.up;
    drag.up = [this, follow, under](Pt p) {
        follow(p);
        if (doc && !hasTextSelection()) select(under);
    };
}

void Window::pageDouble(Pt p) {
    int page = pageAt(p);
    if (page < 0 || tool != Tool::Select) return;
    Pt q = toPage(page, p);
    Obj* o = byId(objectAt(page, q));
    if (o && o->kind == Kind::Text) {
        drag = {};
        ReleaseCapture();
        startEditing(o->id);
    }
}

void Window::startMove(int page, Pt from, int id) {
    Obj* o = byId(id);
    float x = o->x, y = o->y;
    Box b = objectBox(*o);
    float w = widthOf(b), h = heightOf(b);
    auto moved = std::make_shared<bool>(false);
    drag.move = [=, this](Pt at) {
        Pt q = toPage(page, at);
        if (!*moved && std::hypot(q.x - from.x, q.y - from.y) * zoom < 3) return;
        *moved = true;
        if (Obj* t = byId(id)) {
            PageSize s = doc->size(page);
            t->x = clampTo(x + q.x - from.x, 8 - w, s.w - 8);
            t->y = clampTo(y + q.y - from.y, 8 - h, s.h - 8);
        }
    };
    drag.up = [this, moved](Pt) { if (*moved) commit(); };
}

void Window::startResize(int page, Pt from) {
    Obj* o = byId(selected);
    if (!o) return;
    int id = o->id;
    Box b = objectBox(*o);
    float bw = widthOf(b), bh = heightOf(b), w = o->w, h = o->h, size = o->size;
    drag.move = [=, this](Pt at) {
        Pt q = toPage(page, at);
        Obj* t = byId(id);
        if (!t) return;
        // project the drag onto the box diagonal so the aspect ratio is kept
        float k = 1 + ((q.x - from.x) * bw + (q.y - from.y) * bh) / std::max(1.0f, bw * bw + bh * bh);
        k = std::max(k, 10 / std::max({ bw, bh, 10.0f }));
        if (t->kind == Kind::Text) t->size = std::round(clampTo(size * k, 6.0f, 144.0f) * 10) / 10;
        else { t->w = w * k; t->h = h * k; }
    };
    drag.up = [this](Pt) { commit(); };
}

void Window::startStroke(int page, Pt from) {
    bool highlight = tool == Tool::Highlight;
    const bool dismissing = highlight && (hasTextSelection() || byId(selected));
    selected = 0;
    selA = selB = {};
    const Style& s = highlight ? settings.highlight : settings.draw;
    stroking = {};
    stroking.id = -1;                   // marks points that are still in page coordinates
    stroking.kind = Kind::Draw;
    stroking.page = page;
    stroking.highlight = highlight;
    stroking.color = s.color;
    stroking.width = s.width;
    stroking.points = { from };
    drag.move = [this, page](Pt at) {
        if (stroking.points.empty()) return;
        Pt q = toPage(page, at), last = stroking.points.back();
        if (std::hypot(q.x - last.x, q.y - last.y) * zoom >= 1.5f) stroking.points.push_back(q);
    };
    drag.up = [this, dismissing](Pt) {
        if (!doc || stroking.points.empty()) return;
        Obj o = std::move(stroking);
        stroking = {};
        if (dismissing && o.points.size() == 1) return;     // the click only let go of what was selected
        // a click with the highlighter on a highlight takes it away rather than adding a dot
        Obj* under = o.highlight && o.points.size() == 1 ? byId(objectAt(o.page, o.points[0], true)) : nullptr;
        if (under && under->highlight) removeObject(under->id);
        else {
            const bool marker = o.highlight;
            addStroke(objects, std::move(o));
            // a highlight stays selected; a drawn line does not, as the next one usually follows
            if (marker) select(objects.back().id);
            else justMade({ objects.back().id });
        }
        commit();
    };
}

void Window::addStroke(std::vector<Obj>& to, Obj o) {
    float pad = o.width / 2, x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (auto q : o.points) { x0 = std::min(x0, q.x); y0 = std::min(y0, q.y); x1 = std::max(x1, q.x); y1 = std::max(y1, q.y); }
    o.id = nextId++;
    o.x = x0 - pad;
    o.y = y0 - pad;
    o.w = o.bw = x1 - x0 + o.width;
    o.h = o.bh = y1 - y0 + o.width;
    for (auto& q : o.points) { q.x -= o.x; q.y -= o.y; }
    to.push_back(std::move(o));
}

void Window::startErase(Pt from) {
    finishEditing();
    selected = 0;
    auto eraseAt = [this](Pt at) {
        int page = pageAt(at);
        if (page < 0) return;
        if (int id = objectAt(page, toPage(page, at), true)) removeObject(id);
    };
    eraseAt(from);
    drag.move = eraseAt;
    drag.up = [this](Pt) { commit(); };
}

/* ================= Text editing ================= */
static void setClipboardText(HWND owner, const std::wstring& s) {
    std::wstring out;
    for (wchar_t c : s) {
        if (c == L'\n' && (out.empty() || out.back() != L'\r')) out += L'\r';
        out += c;
    }
    if (!OpenClipboard(owner)) return;
    EmptyClipboard();
    if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (out.size() + 1) * sizeof(wchar_t))) {
        memcpy(GlobalLock(g), out.c_str(), (out.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(g);
        if (!SetClipboardData(CF_UNICODETEXT, g)) GlobalFree(g);
    }
    CloseClipboard();
}

static std::wstring clipboardText(HWND owner) {
    std::wstring s;
    if (!OpenClipboard(owner)) return s;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (auto p = static_cast<const wchar_t*>(GlobalLock(h))) {
            for (size_t i = 0, n = GlobalSize(h) / sizeof(wchar_t); i < n && p[i]; i++)
                if (p[i] != L'\r') s += p[i];
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return s;
}

void Window::startEditing(int id) {
    if (editing == id) return;
    finishEditing();
    Obj* o = byId(id);
    if (!o) return;
    selected = editing = id;
    caret = anchor = o->text.size();
    // the key that started the editing must not type into it
    MSG pending;
    PeekMessageW(&pending, hwnd, WM_CHAR, WM_CHAR, PM_REMOVE);
    invalidate();
}

void Window::finishEditing() {
    if (!editing) return;
    int id = editing;
    editing = 0;
    Obj* o = byId(id);
    if (!o) return;
    bool blank = std::all_of(o->text.begin(), o->text.end(), [](wchar_t c) { return iswspace(c); });
    if (blank) removeObject(id);
    commit();
    updateTitle();
    invalidate();
}

void Window::editInsert(const std::wstring& s) {
    Obj* o = byId(editing);
    if (!o) return;
    size_t from = std::min({ caret, anchor, o->text.size() }), to = std::min(std::max(caret, anchor), o->text.size());
    if (o->text.size() + s.size() > 20000) return;
    o->text.replace(from, to - from, s);
    caret = anchor = from + s.size();
    changed();
}

size_t Window::caretFromPoint(const Obj& o, Pt p) {
    Com<IDWriteTextLayout> layout;
    layout.p = textLayout(o.text, o.font, o.size, o.bold);
    if (!layout) return o.text.size();
    BOOL trailing = FALSE, in = FALSE;
    DWRITE_HIT_TEST_METRICS m{};
    layout->HitTestPoint(p.x - o.x, p.y - o.y, &trailing, &in, &m);
    return std::min<size_t>(m.textPosition + (trailing ? m.length : 0), o.text.size());
}

void Window::paintCaret(const Obj& o, IDWriteTextLayout* layout, const Box&) {
    size_t from = std::min({ caret, anchor, o.text.size() }), to = std::min(std::max(caret, anchor), o.text.size());
    if (to > from) {
        UINT32 n = 0;
        layout->HitTestTextRange((UINT32)from, (UINT32)(to - from), o.x, o.y, nullptr, 0, &n);
        std::vector<DWRITE_HIT_TEST_METRICS> m(n);
        if (n && SUCCEEDED(layout->HitTestTextRange((UINT32)from, (UINT32)(to - from), o.x, o.y, m.data(), n, &n)))
            for (auto& r : m) fill(box(r.left, r.top, r.width, r.height), 0x3c6eff, 0, 0.3f);
    }
    float x = 0, y = 0;
    DWRITE_HIT_TEST_METRICS m{};
    layout->HitTestTextPosition((UINT32)std::min(caret, o.text.size()), FALSE, &x, &y, &m);
    float width = 1.6f / zoom;
    fill(box(o.x + x - width / 2, o.y + y, width, o.size * LINE), inkColor(0x111111));
}

void Window::editKey(WPARAM vk) {
    Obj* o = byId(editing);
    if (!o) return;
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    std::wstring& t = o->text;
    caret = std::min(caret, t.size());
    anchor = std::min(anchor, t.size());
    size_t from = std::min(caret, anchor), to = std::max(caret, anchor);
    auto previous = [&](size_t i) { return !i ? 0 : i - (i > 1 && IS_LOW_SURROGATE(t[i - 1]) ? 2 : 1); };
    auto next = [&](size_t i) { return i >= t.size() ? t.size() : i + (i + 1 < t.size() && IS_HIGH_SURROGATE(t[i]) ? 2 : 1); };
    auto moveTo = [&](size_t i) { caret = i; if (!shift) anchor = i; };

    if (vk == VK_ESCAPE) return finishEditing();
    if (ctrl) {
        if (vk == 'A') { anchor = 0; caret = t.size(); }
        else if (vk == 'C' || vk == 'X') {
            if (to > from) setClipboardText(hwnd, t.substr(from, to - from));
            if (vk == 'X' && to > from) editInsert(L"");
        } else if (vk == 'V') editInsert(clipboardText(hwnd));
        else if (vk == 'Z') undo(shift);
        else if (vk == 'Y') undo(true);
        else if (vk == 'S') save();
        else if (vk == VK_OEM_4) resizeText(-1);          // Ctrl+[
        else if (vk == VK_OEM_6) resizeText(1);           // Ctrl+]
        return;
    }
    if (vk == VK_LEFT) moveTo(!shift && to > from ? from : previous(caret));
    else if (vk == VK_RIGHT) moveTo(!shift && to > from ? to : next(caret));
    else if (vk == VK_HOME) {
        size_t at = caret ? t.rfind(L'\n', caret - 1) : std::wstring::npos;
        moveTo(at == std::wstring::npos ? 0 : at + 1);
    } else if (vk == VK_END) {
        size_t at = t.find(L'\n', caret);
        moveTo(at == std::wstring::npos ? t.size() : at);
    } else if (vk == VK_UP || vk == VK_DOWN) {
        Com<IDWriteTextLayout> layout;
        layout.p = textLayout(t, o->font, o->size, o->bold);
        if (!layout) return;
        float x = 0, y = 0;
        DWRITE_HIT_TEST_METRICS m{};
        layout->HitTestTextPosition((UINT32)caret, FALSE, &x, &y, &m);
        y += (vk == VK_UP ? -0.5f : 1.5f) * o->size * LINE;
        if (y >= 0) moveTo(caretFromPoint(*o, { o->x + x, o->y + y }));
    } else if (vk == VK_BACK || vk == VK_DELETE) {
        if (to == from) anchor = vk == VK_BACK ? previous(caret) : next(caret);
        if (anchor != caret) editInsert(L"");
    }
}

/* ================= Images ================= */
void Window::chooseImage() {
    auto files = chooseFiles(hwnd, L"Images", L"*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp", false);
    if (files.empty()) return;
    Bytes data;
    if (!readFile(files[0], data)) return toast(L"Could not read that image", true);
    addImage(data, nullptr, -1);
}

void Window::addImage(const Bytes& file, const Pt* at, int page) {
    if (!doc) return;
    Image img;
    Bytes encoded;
    if (!decodeImage(file, img, 2400) || !encodeImage(img, isJpeg(file), encoded)) return toast(L"This image format is not supported", true);
    placeImage(std::move(encoded), img.w, img.h, 0.5f, at, page);
}

// puts an image at `at` (page points), or in the middle of what is on screen
void Window::placeImage(Bytes file, int pw, int ph, float widthShare, const Pt* at, int page) {
    if (!doc || pw <= 0 || ph <= 0) return;
    finishEditing();
    int i = at ? page : currentPage();
    PageSize s = doc->size(i);
    float w = std::min(s.w * widthShare, (float)pw);
    w = std::max(w, std::min(80.0f, s.w));
    float h = w * ph / pw;
    if (h > s.h * 0.6f) { h = s.h * 0.6f; w = h * pw / ph; }
    float cx, cy;
    if (at) { cx = at->x; cy = at->y; }
    else {
        Box b = pageBox(i);
        cx = s.w / 2;
        cy = ((std::max(b.top, view.top) + std::min(b.bottom, view.bottom)) / 2 - b.top) / zoom;
    }
    int asset = 0, highest = 0;
    for (auto& a : assets) {
        if (a.second.file == file) asset = a.first;
        highest = std::max(highest, a.first);
    }
    if (!asset) {
        asset = highest + 1;
        assets[asset] = { std::move(file), pw, ph };
    }
    Obj o;
    o.id = nextId++;
    o.kind = Kind::Image;
    o.page = i;
    o.asset = asset;
    o.x = clampTo(cx - w / 2, 0.0f, std::max(0.0f, s.w - w));
    o.y = clampTo(cy - h / 2, 0.0f, std::max(0.0f, s.h - h));
    o.w = w;
    o.h = h;
    objects.push_back(o);
    tool = Tool::Select;
    select(o.id);
    commit();
}

void Window::pasteImage() {
    if (!signOpen && !viewing()) return;
    Bytes file;
    std::wstring path;
    UINT pngFormat = RegisterClipboardFormatW(L"PNG");
    if (!OpenClipboard(hwnd)) return;
    if (HANDLE h = GetClipboardData(pngFormat)) {
        auto p = static_cast<const uint8_t*>(GlobalLock(h));
        if (p) { file.assign(p, p + GlobalSize(h)); GlobalUnlock(h); }
    } else if (HANDLE files = GetClipboardData(CF_HDROP)) {
        wchar_t buffer[32768];
        if (DragQueryFileW((HDROP)files, 0, buffer, 32768)) path = buffer;
    } else if (HBITMAP bitmap = (HBITMAP)GetClipboardData(CF_BITMAP)) {
        Com<IWICBitmap> source;
        Com<IWICFormatConverter> converter;
        if (SUCCEEDED(wicFactory()->CreateBitmapFromHBITMAP(bitmap, nullptr, WICBitmapIgnoreAlpha, &source))
            && SUCCEEDED(wicFactory()->CreateFormatConverter(&converter))
            && SUCCEEDED(converter->Initialize(source, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
            Image img;
            UINT w = 0, h = 0;
            converter->GetSize(&w, &h);
            if (w && h && w < 12000 && h < 12000) {
                img.w = w;
                img.h = h;
                img.px.resize((size_t)w * h * 4);
                if (SUCCEEDED(converter->CopyPixels(nullptr, w * 4, (UINT)img.px.size(), img.px.data()))) {
                    for (size_t i = 3; i < img.px.size(); i += 4) img.px[i] = 255;
                    encodeImage(img, false, file);
                }
            }
        }
    }
    CloseClipboard();
    if (!path.empty() && !readFile(path, file)) file.clear();
    if (file.empty()) return;
    if (signOpen) useSignatureFile(file, L"");
    else addImage(file, nullptr, -1);
}

void Window::drop(HDROP handle) {
    std::vector<std::wstring> pdfs, others;
    UINT n = DragQueryFileW(handle, 0xFFFFFFFF, nullptr, 0);
    for (UINT i = 0; i < n; i++) {
        wchar_t path[32768];
        if (DragQueryFileW(handle, i, path, 32768)) (endsWithPdf(path) ? pdfs : others).push_back(path);
    }
    POINT point{};
    DragQueryPoint(handle, &point);
    DragFinish(handle);
    focus();
    if (passDone) return;
    if (signOpen) {
        if (!others.empty()) chooseSignatureImage(others[0]);
        return;
    }
    if (mode == Mode::Merge) {
        if (!others.empty()) toast(L"Only PDF files can be merged", true);
        return addToMerge(pdfs);
    }
    for (auto& path : pdfs) {
        if (!hasDocument()) openDocument(path);
        else openPath(path);
    }
    if (pdfs.empty() && !others.empty() && viewing()) {
        Pt p{ point.x / scale, point.y / scale };
        int page = pageAt(p);
        Bytes data;
        if (!readFile(others[0], data)) return;
        if (page >= 0) {
            Pt q = toPage(page, p);
            addImage(data, &q, page);
        } else addImage(data, nullptr, -1);
    }
}

/* ================= Saving ================= */
// Save writes the file itself and keeps the additions editable. Save engraved writes a copy to send, in which
// they are part of the pages
void Window::save(bool engraved) {
    if (!doc) return;
    finishEditing();
    std::wstring path = docPath;
    if (engraved || neverSaved || path.empty()) {
        std::wstring name = endsWithPdf(docName) ? docName.substr(0, docName.size() - 4) : docName;
        name += engraved ? L" (engraved).pdf" : L".pdf";
        path = chooseSavePath(hwnd, folderOf(docPath), name);
        if (path.empty()) return;
        if (engraved && lower(path) == lower(docPath))
            return toast(L"Choose another name: the engraved copy would replace the one you can still edit", true);
    }
    HCURSOR before = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    Bytes out;
    std::wstring error;
    bool ok = objects.empty() || buildPdf(*doc, objects, assets, out, error, engraved);
    const Bytes& result = objects.empty() ? doc->bytes() : out;
    if (ok && !writeFileSafe(path, result.data(), result.size())) {
        ok = false;
        error = L"the file could not be written (is it open in another program, or the disk full?)";
    }
    SetCursor(before);
    if (!ok) return toast(L"Could not save the PDF: " + error, true);
    std::wstring savedKey = wide(sha256Hex(result));
    saveMarks(savedKey);                      // the saved copy keeps the bookmarks
    savePlace(savedKey);                      // and the reading position
    if (engraved) return toast(L"Engraved " + fileName(path));       // the document being edited is as it was
    markKey = savedKey;                       // later bookmarks go with the file as it now is
    saved = objects;
    if (neverSaved) {
        neverSaved = false;
        docPath = path;
        docName = fileName(path);
        rememberLast(path);
        noteOpened();
    }
    autosave();
    updateTitle();
    toast(L"Saved " + fileName(path));
}
