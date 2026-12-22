#include "pdf.h"
#include <cmath>

void initPdfium() {
    static bool done = false;
    if (done) return;
    FPDF_LIBRARY_CONFIG config{};
    config.version = 2;
    FPDF_InitLibraryWithConfig(&config);
    done = true;
}

static std::wstring loadError() {
    switch (FPDF_GetLastError()) {
    case FPDF_ERR_FORMAT: return L"the file is not a PDF or is damaged";
    case FPDF_ERR_SECURITY: return L"its protection scheme is not supported";
    case FPDF_ERR_PASSWORD: return L"a password is needed";
    default: return L"it could not be read";
    }
}

std::unique_ptr<Document> Document::open(Bytes bytes, const std::string& password, bool& needPassword, std::wstring& error) {
    initPdfium();
    needPassword = false;
    std::unique_ptr<Document> d(new Document());
    d->data = std::move(bytes);
    d->pass = password;
    d->doc = FPDF_LoadMemDocument64(d->data.data(), d->data.size(), password.empty() ? nullptr : password.c_str());
    if (!d->doc) {
        needPassword = FPDF_GetLastError() == FPDF_ERR_PASSWORD;
        error = loadError();
        return nullptr;
    }
    d->formInfo.version = 2;
    d->form = FPDFDOC_InitFormFillEnvironment(d->doc, &d->formInfo);
    int n = FPDF_GetPageCount(d->doc);
    if (n <= 0) { error = L"it has no pages"; return nullptr; }
    d->sizes.resize(n);
    for (int i = 0; i < n; i++) {
        FS_SIZEF s{};
        if (FPDF_GetPageSizeByIndexF(d->doc, i, &s) && s.width > 0 && s.height > 0) d->sizes[i] = { s.width, s.height };
    }
    return d;
}

Document::~Document() {
    for (auto& p : loaded) close(p);
    if (form) FPDFDOC_ExitFormFillEnvironment(form);
    if (doc) FPDF_CloseDocument(doc);
}

float Document::widest() const {
    float w = 1;
    for (auto& s : sizes) w = std::max(w, s.w);
    return w;
}

void Document::close(Page& p) {
    if (p.text) FPDFText_ClosePage(p.text);
    if (p.page) {
        if (form) FORM_OnBeforeClosePage(p.page, form);
        FPDF_ClosePage(p.page);
    }
}

Document::Page* Document::page(int i) {
    if (i < 0 || i >= count()) return nullptr;
    for (auto it = loaded.begin(); it != loaded.end(); ++it)
        if (it->index == i) {
            loaded.splice(loaded.begin(), loaded, it);
            return &loaded.front();
        }
    Page p{ i, FPDF_LoadPage(doc, i), nullptr };
    if (!p.page) return nullptr;
    if (form) FORM_OnAfterLoadPage(p.page, form);
    p.text = FPDFText_LoadPage(p.page);
    loaded.push_front(p);
    trim(8);
    return &loaded.front();
}

void Document::trim(size_t keep) {
    while (loaded.size() > keep) {
        close(loaded.back());
        loaded.pop_back();
    }
}

bool Document::render(int i, int pageW, int pageH, int x, int y, Image& out) {
    Page* p = page(i);
    if (!p || out.empty()) return false;
    out.px.assign((size_t)out.w * out.h * 4, 0xFF);
    FPDF_BITMAP bitmap = FPDFBitmap_CreateEx(out.w, out.h, FPDFBitmap_BGRA, out.px.data(), out.w * 4);
    if (!bitmap) return false;
    FPDF_RenderPageBitmap(bitmap, p->page, -x, -y, pageW, pageH, 0, FPDF_ANNOT);
    if (form) FPDF_FFLDraw(form, bitmap, p->page, -x, -y, pageW, pageH, 0, FPDF_ANNOT);
    FPDFBitmap_Destroy(bitmap);
    return true;
}

// FPDF conversions work on whole device pixels, so a fine grid keeps them precise
constexpr int GRID = 100;

void Document::toPdf(int i, float vx, float vy, double& px, double& py) {
    px = vx; py = vy;
    Page* p = page(i);
    if (p) FPDF_DeviceToPage(p->page, 0, 0, (int)std::lround(sizes[i].w * GRID), (int)std::lround(sizes[i].h * GRID), 0,
                             (int)std::lround(vx * GRID), (int)std::lround(vy * GRID), &px, &py);
}

Rect Document::toView(int i, double left, double top, double right, double bottom) {
    Page* p = page(i);
    if (!p) return {};
    int w = (int)std::lround(sizes[i].w * GRID), h = (int)std::lround(sizes[i].h * GRID);
    int ax, ay, bx, by;
    FPDF_PageToDevice(p->page, 0, 0, w, h, 0, left, top, &ax, &ay);
    FPDF_PageToDevice(p->page, 0, 0, w, h, 0, right, bottom, &bx, &by);
    return { std::min(ax, bx) / (float)GRID, std::min(ay, by) / (float)GRID,
             std::max(ax, bx) / (float)GRID, std::max(ay, by) / (float)GRID };
}

// bounding boxes of the image objects, also those nested inside forms, in PDF user space
static void findImages(FPDF_PAGEOBJECT obj, const FS_MATRIX& outer, int depth, std::vector<FS_RECTF>& out) {
    int type = FPDFPageObj_GetType(obj);
    if (type == FPDF_PAGEOBJ_IMAGE) {
        float l, b, r, t;
        if (!FPDFPageObj_GetBounds(obj, &l, &b, &r, &t)) return;
        FS_RECTF box{ 1e9f, -1e9f, -1e9f, 1e9f };      // left, top, right, bottom
        for (int corner = 0; corner < 4; corner++) {
            float x = corner & 1 ? r : l, y = corner & 2 ? t : b;
            float px = outer.a * x + outer.c * y + outer.e, py = outer.b * x + outer.d * y + outer.f;
            box = { std::min(box.left, px), std::max(box.top, py), std::max(box.right, px), std::min(box.bottom, py) };
        }
        out.push_back(box);
    } else if (type == FPDF_PAGEOBJ_FORM && depth < 8) {
        FS_MATRIX m{ 1, 0, 0, 1, 0, 0 };
        FPDFPageObj_GetMatrix(obj, &m);
        FS_MATRIX both{ m.a * outer.a + m.b * outer.c, m.a * outer.b + m.b * outer.d,
                        m.c * outer.a + m.d * outer.c, m.c * outer.b + m.d * outer.d,
                        m.e * outer.a + m.f * outer.c + outer.e, m.e * outer.b + m.f * outer.d + outer.f };
        for (int i = 0, n = FPDFFormObj_CountObjects(obj); i < n; i++) findImages(FPDFFormObj_GetObject(obj, i), both, depth + 1, out);
    }
}

const std::vector<Rect>& Document::pictures(int i) {
    auto cached = pictureCache.find(i);
    if (cached != pictureCache.end()) return cached->second;
    std::vector<Rect>& out = pictureCache[i];
    Page* p = page(i);
    if (!p) return out;
    std::vector<FS_RECTF> found;
    for (int n = 0, count = FPDFPage_CountObjects(p->page); n < count; n++)
        findImages(FPDFPage_GetObject(p->page, n), { 1, 0, 0, 1, 0, 0 }, 0, found);
    PageSize s = sizes[i];
    int white = -1;                     // whether the page as a whole is mostly white, worked out only if needed
    for (auto& f : found) {
        Rect r = toView(i, f.left, f.top, f.right, f.bottom);
        r = { std::max(r.x0, 0.0f), std::max(r.y0, 0.0f), std::min(r.x1, s.w), std::min(r.y1, s.h) };
        if (r.x1 - r.x0 < 1 || r.y1 - r.y0 < 1) continue;
        if ((r.x1 - r.x0) * (r.y1 - r.y0) > s.w * s.h * 0.8f) {
            if (white < 0) {
                Image preview;
                preview.w = 100;
                preview.h = std::max(1, (int)(100 * s.h / s.w));
                size_t bright = 0;
                if (render(i, preview.w, preview.h, 0, 0, preview))
                    for (size_t at = 0; at < preview.px.size(); at += 4)
                        bright += preview.px[at] > 200 && preview.px[at + 1] > 200 && preview.px[at + 2] > 200;
                white = bright > (size_t)preview.w * preview.h * 6 / 10;
            }
            if (white) continue;
        }
        out.push_back(r);
    }
    // a cover: pictures fill much of the first page, so all of it stays as printed rather than half dark
    if (i == 0) {
        float covered = 0;
        for (auto& r : out) covered += (r.x1 - r.x0) * (r.y1 - r.y0);
        if (covered > s.w * s.h * 0.4f) out.assign(1, { 0, 0, s.w, s.h });
    }
    return out;
}

int Document::charAt(int i, float vx, float vy, float tolerance) {
    double x, y;
    toPdf(i, vx, vy, x, y);
    Page* p = page(i);
    if (!p || !p->text) return -1;
    int at = FPDFText_GetCharIndexAtPos(p->text, x, y, tolerance, tolerance);
    return at < 0 ? -1 : at;
}

static bool wordChar(unsigned c) {
    wchar_t w = (wchar_t)c;
    WORD kind = 0, marks = 0;
    if (c > 0xFFFF) return false;
    GetStringTypeW(CT_CTYPE1, &w, 1, &kind);
    GetStringTypeW(CT_CTYPE3, &w, 1, &marks);          // accents and vowel signs stay with their letter
    return c == L'_' || (kind & (C1_ALPHA | C1_DIGIT)) || (marks & (C3_NONSPACING | C3_DIACRITIC | C3_VOWELMARK) && !(kind & C1_PUNCT));
}
static bool lineEnd(unsigned c) { return c == L'\r' || c == L'\n'; }
static bool blank(unsigned c) { return c == 0 || c == L' ' || c == L'\t' || c == 0xA0 || lineEnd(c); }

std::pair<int, int> Document::wordAt(int i, int at) {
    Page* p = page(i);
    if (!p || !p->text) return { -1, -1 };
    int n = FPDFText_CountChars(p->text);
    auto code = [&](int k) { return k < 0 || k >= n ? 0u : FPDFText_GetUnicode(p->text, k); };
    if (at < 0 || at >= n || blank(code(at))) return { -1, -1 };
    // an apostrophe between letters, or a point or comma between digits, does not end the word
    auto inWord = [&](int k) {
        unsigned c = code(k), a = code(k - 1), b = code(k + 1);
        if (wordChar(c)) return true;
        if (c == L'\'' || c == 0x2019) return wordChar(a) && wordChar(b);
        return (c == L'.' || c == L',') && iswdigit((wint_t)a) && iswdigit((wint_t)b);
    };
    int first = at, last = at;
    if (!inWord(at)) return { first, last };            // punctuation is taken by itself
    while (inWord(first - 1)) first--;
    while (inWord(last + 1)) last++;
    return { first, last };
}

std::pair<int, int> Document::lineAt(int i, int at) {
    Page* p = page(i);
    if (!p || !p->text) return { -1, -1 };
    int n = FPDFText_CountChars(p->text);
    if (at < 0 || at >= n || lineEnd(FPDFText_GetUnicode(p->text, at))) return { -1, -1 };
    // PDFium puts a line break after each line, except where a hyphenated word runs on
    auto breaks = [&](int k) { return lineEnd(FPDFText_GetUnicode(p->text, k)); };
    auto hyphen = [&](int k) { return FPDFText_IsHyphen(p->text, k) == 1; };
    int first = at, last = at;
    while (first > 0 && !breaks(first - 1) && !hyphen(first - 1)) first--;
    while (last + 1 < n && !hyphen(last) && !breaks(last + 1)) last++;
    return { first, last };
}

std::vector<Rect> Document::textRects(int i, int start, int n) {
    std::vector<Rect> out;
    Page* p = page(i);
    if (!p || !p->text || n <= 0) return out;
    int rects = FPDFText_CountRects(p->text, start, n);
    for (int r = 0; r < rects; r++) {
        double left, top, right, bottom;
        if (FPDFText_GetRect(p->text, r, &left, &top, &right, &bottom)) out.push_back(toView(i, left, top, right, bottom));
    }
    return out;
}

std::wstring Document::textOf(int i, int start, int n) {
    Page* p = page(i);
    if (!p || !p->text || n <= 0) return {};
    std::vector<unsigned short> buffer(n * 2 + 1);
    int got = FPDFText_GetText(p->text, start, n, buffer.data());
    if (got <= 1) return {};
    return std::wstring(reinterpret_cast<wchar_t*>(buffer.data()), std::min((size_t)got - 1, buffer.size()));
}

std::vector<std::pair<int, int>> Document::find(int i, const std::wstring& query) {
    std::vector<std::pair<int, int>> out;
    Page* p = page(i);
    if (!p || !p->text || query.empty()) return out;
    FPDF_SCHHANDLE search = FPDFText_FindStart(p->text, reinterpret_cast<FPDF_WIDESTRING>(query.c_str()), 0, 0);
    if (!search) return out;
    while (FPDFText_FindNext(search)) out.push_back({ FPDFText_GetSchResultIndex(search), FPDFText_GetSchCount(search) });
    FPDFText_FindClose(search);
    return out;
}

static void readAction(FPDF_DOCUMENT doc, FPDF_ACTION action, int& target, std::string& url) {
    if (!action) return;
    auto type = FPDFAction_GetType(action);
    if (type == PDFACTION_GOTO) {
        if (FPDF_DEST dest = FPDFAction_GetDest(doc, action)) target = FPDFDest_GetDestPageIndex(doc, dest);
    } else if (type == PDFACTION_URI) {
        unsigned long n = FPDFAction_GetURIPath(doc, action, nullptr, 0);
        if (n > 1 && n < 8192) {
            url.resize(n);
            FPDFAction_GetURIPath(doc, action, url.data(), n);
            url.resize(n - 1);
        }
    }
}

bool Document::linkAt(int i, float vx, float vy, int& target, std::string& url) {
    target = -1;
    url.clear();
    double x, y;
    toPdf(i, vx, vy, x, y);
    Page* p = page(i);
    if (!p) return false;
    FPDF_LINK link = FPDFLink_GetLinkAtPoint(p->page, x, y);
    if (!link) return false;
    if (FPDF_DEST dest = FPDFLink_GetDest(doc, link)) target = FPDFDest_GetDestPageIndex(doc, dest);
    else readAction(doc, FPDFLink_GetAction(link), target, url);
    return target >= 0 || !url.empty();
}

std::vector<OutlineItem> Document::outline() {
    std::vector<OutlineItem> out;
    // depth and total are capped because a damaged outline can loop back on itself
    auto walk = [&](auto&& self, FPDF_BOOKMARK parent, int depth) -> void {
        for (FPDF_BOOKMARK b = FPDFBookmark_GetFirstChild(doc, parent); b && out.size() < 5000; b = FPDFBookmark_GetNextSibling(doc, b)) {
            OutlineItem item;
            item.depth = depth;
            unsigned long n = FPDFBookmark_GetTitle(b, nullptr, 0);
            if (n >= 2 && n < 8192) {
                std::wstring title(n / 2, 0);
                FPDFBookmark_GetTitle(b, title.data(), n);
                title.resize(n / 2 - 1);
                item.title = title;
            }
            if (FPDF_DEST dest = FPDFBookmark_GetDest(doc, b)) item.page = FPDFDest_GetDestPageIndex(doc, dest);
            else readAction(doc, FPDFBookmark_GetAction(b), item.page, item.url);
            out.push_back(item);
            if (depth < 12) self(self, b, depth + 1);
        }
    };
    walk(walk, nullptr, 0);
    return out;
}

/* ---------- Saving ---------- */

namespace {

struct Sink : FPDF_FILEWRITE {
    Bytes* out;
    static int write(FPDF_FILEWRITE* self, const void* data, unsigned long size) {
        auto b = static_cast<const uint8_t*>(data);
        auto out = static_cast<Sink*>(self)->out;
        out->insert(out->end(), b, b + size);
        return 1;
    }
};

bool save(FPDF_DOCUMENT doc, Bytes& out) {
    out.clear();
    Sink sink;
    sink.version = 1;
    sink.WriteBlock = &Sink::write;
    sink.out = &out;
    return FPDF_SaveAsCopy(doc, &sink, FPDF_NO_INCREMENTAL) != 0 && !out.empty();
}

// the PDF standard fonts only cover the Windows Western set
bool encodable(const std::wstring& s) {
    if (s.empty()) return true;
    BOOL replaced = FALSE;
    for (wchar_t c : s) if (c < 32 && c != L'\n') return false;
    WideCharToMultiByte(1252, WC_NO_BEST_FIT_CHARS, s.data(), (int)s.size(), nullptr, 0, nullptr, &replaced);
    return !replaced;
}

// matrix from "view space, y up" to PDF user space
struct Placement { double a, b, c, d, e, f; };

bool addImage(FPDF_DOCUMENT doc, FPDF_PAGE page, const Placement& m, const Image* pixels, const Bytes* jpeg,
              float x, float y, float w, float h) {
    FPDF_PAGEOBJECT object = FPDFPageObj_NewImageObj(doc);
    if (!object) return false;
    bool ok = false;
    if (jpeg) {
        struct Source { const Bytes* data; } source{ jpeg };
        FPDF_FILEACCESS access{};
        access.m_FileLen = (unsigned long)jpeg->size();
        access.m_Param = &source;
        access.m_GetBlock = [](void* param, unsigned long at, unsigned char* buffer, unsigned long size) -> int {
            const Bytes& data = *static_cast<Source*>(param)->data;
            if (at > data.size() || size > data.size() - at) return 0;
            memcpy(buffer, data.data() + at, size);
            return 1;
        };
        ok = FPDFImageObj_LoadJpegFileInline(nullptr, 0, object, &access) != 0;
    } else if (pixels && !pixels->empty()) {
        FPDF_BITMAP bitmap = FPDFBitmap_CreateEx(pixels->w, pixels->h, FPDFBitmap_BGRA,
                                                 const_cast<uint8_t*>(pixels->px.data()), pixels->w * 4);
        if (bitmap) {
            ok = FPDFImageObj_SetBitmap(nullptr, 0, object, bitmap) != 0;
            FPDFBitmap_Destroy(bitmap);
        }
    }
    if (!ok) { FPDFPageObj_Destroy(object); return false; }
    FPDFPageObj_Transform(object, w, 0, 0, h, x, y);
    FPDFPageObj_Transform(object, m.a, m.b, m.c, m.d, m.e, m.f);
    FPDFPage_InsertObject(page, object);
    return true;
}

}

bool buildPdf(Document& source, const std::vector<Obj>& objects, const Assets& assets, Bytes& out, std::wstring& error) {
    bool needPassword = false;
    // work on a second copy so the document on screen stays untouched
    auto copy = Document::open(source.bytes(), source.password(), needPassword, error);
    if (!copy) return false;
    FPDF_DOCUMENT doc = copy->handle();
    std::map<std::string, FPDF_FONT> fonts;
    auto cleanup = [&] { for (auto& f : fonts) if (f.second) FPDFFont_Close(f.second); };

    for (int i = 0; i < copy->count(); i++) {
        if (std::none_of(objects.begin(), objects.end(), [i](const Obj& o) { return o.page == i; })) continue;
        Document::Page* page = copy->page(i);
        if (!page) { cleanup(); error = L"a page could not be read"; return false; }
        float H = copy->size(i).h;
        double ox, oy, ax, ay, bx, by;
        copy->toPdf(i, 0, H, ox, oy);
        copy->toPdf(i, 100, H, ax, ay);
        copy->toPdf(i, 0, H - 100, bx, by);
        Placement m{ (ax - ox) / 100, (ay - oy) / 100, (bx - ox) / 100, (by - oy) / 100, ox, oy };

        for (const Obj& o : objects) {
            if (o.page != i) continue;
            bool ok = true;
            if (o.kind == Kind::Image) {
                auto it = assets.find(o.asset);
                if (it == assets.end()) continue;
                if (isJpeg(it->second.file)) ok = addImage(doc, page->page, m, nullptr, &it->second.file, o.x, H - o.y - o.h, o.w, o.h);
                else {
                    Image pixels;
                    ok = decodeImage(it->second.file, pixels, 6000) && addImage(doc, page->page, m, &pixels, nullptr, o.x, H - o.y - o.h, o.w, o.h);
                }
            } else if (o.kind == Kind::Draw) {
                Pt start;
                std::vector<Curve> curves;
                smoothPath(placedPoints(o), start, curves);
                if (curves.empty()) continue;
                FPDF_PAGEOBJECT path = FPDFPageObj_CreateNewPath(start.x, H - start.y);
                for (auto& c : curves) FPDFPath_BezierTo(path, c.c1.x, H - c.c1.y, c.c2.x, H - c.c2.y, c.end.x, H - c.end.y);
                FPDFPath_SetDrawMode(path, FPDF_FILLMODE_NONE, 1);
                FPDFPageObj_SetStrokeColor(path, (o.color >> 16) & 255, (o.color >> 8) & 255, o.color & 255, o.highlight ? 115 : 255);
                float kx = o.bw ? o.w / o.bw : 1, ky = o.bh ? o.h / o.bh : 1;
                FPDFPageObj_SetStrokeWidth(path, o.width * std::sqrt(kx * ky));
                FPDFPageObj_SetLineCap(path, FPDF_LINECAP_ROUND);
                FPDFPageObj_SetLineJoin(path, FPDF_LINEJOIN_ROUND);
                if (o.highlight) FPDFPageObj_SetBlendMode(path, "Multiply");
                FPDFPageObj_Transform(path, m.a, m.b, m.c, m.d, m.e, m.f);
                FPDFPage_InsertObject(page->page, path);
            } else {
                std::wstring text;
                for (wchar_t c : o.text) {
                    if (c == L'\t') text += L"    ";
                    else if (c != L'\r') text += c == 0x00A0 ? L' ' : c;
                }
                if (encodable(text)) {
                    const Font& spec = fontOf(o.font);
                    const char* name = o.bold ? spec.bold : spec.regular;
                    FPDF_FONT& font = fonts[name];
                    if (!font) font = FPDFText_LoadStandardFont(doc, name);
                    size_t from = 0;
                    for (int line = 0; font && from <= text.size(); line++) {
                        size_t to = text.find(L'\n', from);
                        if (to == std::wstring::npos) to = text.size();
                        std::wstring part = text.substr(from, to - from);
                        from = to + 1;
                        if (part.empty()) continue;
                        FPDF_PAGEOBJECT t = FPDFPageObj_CreateTextObj(doc, font, o.size);
                        if (!t || !FPDFText_SetText(t, reinterpret_cast<FPDF_WIDESTRING>(part.c_str()))) { ok = false; break; }
                        FPDFPageObj_SetFillColor(t, (o.color >> 16) & 255, (o.color >> 8) & 255, o.color & 255, 255);
                        FPDFPageObj_Transform(t, 1, 0, 0, 1, o.x, H - o.y - (spec.baseline + line * LINE) * o.size);
                        FPDFPageObj_Transform(t, m.a, m.b, m.c, m.d, m.e, m.f);
                        FPDFPage_InsertObject(page->page, t);
                    }
                    ok = ok && font;
                } else {
                    // Arabic, CJK, emoji and the like go in as a picture of the text
                    Image pixels;
                    float w, h;
                    textBox(o, w, h);
                    ok = renderText(o, 4, pixels) && addImage(doc, page->page, m, &pixels, nullptr, o.x, H - o.y - h, w, h);
                }
            }
            if (!ok) { cleanup(); error = L"one of the added items could not be written"; return false; }
        }
        if (!FPDFPage_GenerateContent(page->page)) { cleanup(); error = L"a page could not be written"; return false; }
    }
    bool ok = save(doc, out);
    cleanup();
    if (!ok) error = L"the PDF could not be written";
    return ok;
}

// copies every page of a file into "into" before page "at", and moves "at" past them
static bool importFile(FPDF_DOCUMENT into, const MergeInput& in, size_t number, int& at, std::wstring& error) {
    // loading with PDFium decrypts, so protected files merge with their content intact
    FPDF_DOCUMENT src = FPDF_LoadMemDocument64(in.bytes->data(), in.bytes->size(), in.password.empty() ? nullptr : in.password.c_str());
    if (!src) { error = L"file " + std::to_wstring(number) + L": " + loadError(); return false; }
    int pages = FPDF_GetPageCount(src);
    bool ok = pages > 0 && FPDF_ImportPagesByIndex(into, src, nullptr, 0, at);
    if (ok && in.rotation)
        for (int i = at; i < at + pages; i++) {
            FPDF_PAGE page = FPDF_LoadPage(into, i);
            if (!page) continue;
            FPDFPage_SetRotation(page, (FPDFPage_GetRotation(page) + in.rotation / 90) % 4);
            FPDF_ClosePage(page);
        }
    if (!ok) error = L"the pages of file " + std::to_wstring(number) + L" could not be copied";
    else at += pages;
    FPDF_CloseDocument(src);
    return ok;
}

bool insertPdfs(const MergeInput& base, const std::vector<MergeInput>& added, int at, Bytes& out, std::wstring& error) {
    initPdfium();
    FPDF_DOCUMENT doc = FPDF_LoadMemDocument64(base.bytes->data(), base.bytes->size(), base.password.empty() ? nullptr : base.password.c_str());
    if (!doc) { error = loadError(); return false; }
    at = std::max(0, std::min(at, FPDF_GetPageCount(doc)));
    bool ok = true;
    for (size_t n = 0; ok && n < added.size(); n++) ok = importFile(doc, added[n], n + 1, at, error);
    if (ok) {
        ok = save(doc, out);
        if (!ok) error = L"the merged PDF could not be written";
    }
    FPDF_CloseDocument(doc);
    return ok;
}

bool blankPdf(int pages, PageSize size, Bytes& out) {
    initPdfium();
    FPDF_DOCUMENT doc = FPDF_CreateNewDocument();
    bool ok = doc != nullptr;
    for (int i = 0; ok && i < pages; i++) {
        FPDF_PAGE page = FPDFPage_New(doc, i, size.w, size.h);
        ok = page && FPDFPage_GenerateContent(page);
        if (page) FPDF_ClosePage(page);
    }
    ok = ok && save(doc, out);
    if (doc) FPDF_CloseDocument(doc);
    return ok;
}

bool mergePdfs(const std::vector<MergeInput>& inputs, Bytes& out, std::wstring& error) {
    initPdfium();
    FPDF_DOCUMENT merged = FPDF_CreateNewDocument();
    bool ok = merged != nullptr;
    int at = 0;
    for (size_t n = 0; ok && n < inputs.size(); n++) ok = importFile(merged, inputs[n], n + 1, at, error);
    if (ok) {
        ok = save(merged, out);
        if (!ok) error = L"the merged PDF could not be written";
    }
    if (merged) FPDF_CloseDocument(merged);
    return ok;
}

std::vector<int> pageOwners(const std::vector<int>& pages, int at) {
    std::vector<int> owners;
    for (int file = at < 0 ? 0 : 1; file < (int)pages.size(); file++) owners.insert(owners.end(), pages[file], file);
    if (at >= 0 && !pages.empty()) {
        int before = std::min(at, pages[0]);
        owners.insert(owners.begin(), before, 0);
        owners.insert(owners.end(), pages[0] - before, 0);
    }
    return owners;
}
