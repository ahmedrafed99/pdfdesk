// What was added, kept editable: each thing is saved as a PDF annotation that also remembers how it was made,
// and is lifted back into an editable object on opening. (An engraved copy skips this: see pdf.cpp.)
#include "pdf_internal.h"
#include <fpdf_annot.h>
#include <cmath>

// the annotation entry holding the object's own settings, one character per byte
static const char* const DATA_KEY = "PDFDeskMark";
constexpr wchar_t BYTE_BASE = 0x100;        // so that no byte reads as the end of the string

namespace {

// what is kept of one addition
struct Kept {
    Obj o;
    FS_RECTF box{};                         // where its annotation was put
    Asset asset;                            // the picture, for an image
};

}

static std::wstring encode(const Kept& k) {
    Writer w;
    writeObjects(w, { k.o });
    w.value(k.box);
    w.value(k.asset.w); w.value(k.asset.h); w.blob(k.asset.file);
    std::wstring text;
    for (uint8_t b : w.data) text += (wchar_t)(BYTE_BASE + b);
    return text;
}

static bool decode(const std::wstring& text, Kept& k) {
    Bytes data;
    for (wchar_t c : text) {
        if (c < BYTE_BASE || c > BYTE_BASE + 255) return false;
        data.push_back((uint8_t)(c - BYTE_BASE));
    }
    Reader in(data);
    std::vector<Obj> read = readObjects(in);
    k.box = in.value<FS_RECTF>();
    k.asset.w = in.value<int32_t>();
    k.asset.h = in.value<int32_t>();
    k.asset.file = in.blob();
    if (!in.ok || read.size() != 1) return false;
    k.o = std::move(read[0]);
    return true;
}

namespace {

// the drawing's line in PDF user space
struct Stroke {
    FS_POINTF start{};
    std::vector<FS_POINTF> curves;      // three per segment
    std::vector<FS_POINTF> points;
    FS_RECTF box{};
    float width = 0;
};

}

static bool strokeOf(const Obj& o, const Placement& m, float pageHeight, Stroke& s) {
    Pt start;
    std::vector<Curve> curves;
    std::vector<Pt> placed = placedPoints(o);
    smoothPath(placed, start, curves);
    if (curves.empty()) return false;
    auto user = [&](Pt p) {
        double x = p.x, y = pageHeight - p.y;
        return FS_POINTF{ (float)(m.a * x + m.c * y + m.e), (float)(m.b * x + m.d * y + m.f) };
    };
    s.width = drawnWidth(o) * (float)std::hypot(m.a, m.b);
    s.start = user(start);
    for (auto& c : curves) for (Pt p : { c.c1, c.c2, c.end }) s.curves.push_back(user(p));
    for (Pt p : placed) s.points.push_back(user(p));
    return true;
}

static unsigned alphaOf(const Obj& o) { return o.highlight ? 115 : 255; }

FPDF_PAGEOBJECT drawingObject(const Placement& m, float pageHeight, const Obj& o) {
    Stroke s;
    if (!strokeOf(o, m, pageHeight, s)) return nullptr;
    FPDF_PAGEOBJECT path = FPDFPageObj_CreateNewPath(s.start.x, s.start.y);
    if (!path) return nullptr;
    for (size_t i = 0; i + 2 < s.curves.size(); i += 3)
        FPDFPath_BezierTo(path, s.curves[i].x, s.curves[i].y, s.curves[i + 1].x, s.curves[i + 1].y, s.curves[i + 2].x, s.curves[i + 2].y);
    FPDFPageObj_Transform(path, 1, 0, 0, 1, 0, 0);       // moves nothing, but has the new line measured
    FPDFPath_SetDrawMode(path, FPDF_FILLMODE_NONE, 1);
    FPDFPageObj_SetStrokeColor(path, (o.color >> 16) & 255, (o.color >> 8) & 255, o.color & 255, alphaOf(o));
    FPDFPageObj_SetStrokeWidth(path, s.width);
    FPDFPageObj_SetLineCap(path, FPDF_LINECAP_ROUND);
    FPDFPageObj_SetLineJoin(path, FPDF_LINEJOIN_ROUND);
    if (o.highlight) FPDFPageObj_SetBlendMode(path, "Multiply");
    return path;
}

// the rectangle holding all of them, with room for the width of a line
static FS_RECTF around(const std::vector<FPDF_PAGEOBJECT>& content, float pad) {
    FS_RECTF box{ 1e9f, -1e9f, -1e9f, 1e9f };                       // left, top, right, bottom
    for (FPDF_PAGEOBJECT object : content) {
        float l, b, r, t;
        if (FPDFPageObj_GetBounds(object, &l, &b, &r, &t))
            box = { std::min(box.left, l), std::max(box.top, t), std::max(box.right, r), std::min(box.bottom, b) };
    }
    return { box.left - pad, box.top + pad, box.right + pad, box.bottom - pad };
}

bool addEditable(FPDF_PAGE page, const Placement& m, float pageHeight, const Obj& o, const Asset* asset,
                 const std::vector<FPDF_PAGEOBJECT>& content) {
    const bool drawing = o.kind == Kind::Draw;
    Kept kept{ o, around(content, drawing ? drawnWidth(o) / 2 + 1 : 2), asset ? *asset : Asset{} };
    FPDF_ANNOTATION annot = FPDFPage_CreateAnnot(page, drawing ? FPDF_ANNOT_INK : FPDF_ANNOT_STAMP);
    bool ok = annot && FPDFAnnot_SetRect(annot, &kept.box);
    Stroke s;
    // the colour has to be set before there is an appearance
    if (ok && drawing)
        ok = strokeOf(o, m, pageHeight, s)
            && FPDFAnnot_SetColor(annot, FPDFANNOT_COLORTYPE_Color, (o.color >> 16) & 255, (o.color >> 8) & 255, o.color & 255, alphaOf(o))
            && FPDFAnnot_SetBorder(annot, 0, 0, s.width) && FPDFAnnot_AddInkStroke(annot, s.points.data(), s.points.size()) >= 0;
    ok = ok && FPDFAnnot_SetStringValue(annot, DATA_KEY, reinterpret_cast<FPDF_WIDESTRING>(encode(kept).c_str()))
        && FPDFAnnot_SetFlags(annot, FPDF_ANNOT_FLAG_PRINT);
    for (FPDF_PAGEOBJECT object : content)                      // the annotation owns what it accepts
        if (ok && FPDFAnnot_AppendObject(annot, object)) continue;
        else { ok = false; FPDFPageObj_Destroy(object); }
    if (annot) FPDFPage_CloseAnnot(annot);
    return ok;
}

// something another program has moved or resized is left to that program's version
static bool unmoved(FPDF_ANNOTATION annot, const Kept& k) {
    FS_RECTF at{};
    if (!FPDFAnnot_GetRect(annot, &at)) return false;
    return std::abs(at.left - k.box.left) < 2 && std::abs(at.right - k.box.right) < 2
        && std::abs(at.top - k.box.top) < 2 && std::abs(at.bottom - k.box.bottom) < 2;
}

// the id of this picture among the assets, added if it is new: under the id it had, if that is free
static int assetFor(Assets& assets, int had, Asset&& picture) {
    int highest = 0;
    for (auto& a : assets) {
        if (a.second.file == picture.file) return a.first;
        highest = std::max(highest, a.first);
    }
    const int id = had > 0 && !assets.count(had) ? had : highest + 1;
    assets[id] = std::move(picture);
    return id;
}

std::vector<Obj> Document::liftMarks(Assets& assets) {
    std::vector<Obj> marks;
    for (int i = 0; i < count(); i++) {
        FPDF_PAGE page = FPDF_LoadPage(doc, i);
        if (!page) continue;
        std::vector<Obj> found;
        for (int n = FPDFPage_GetAnnotCount(page) - 1; n >= 0; n--) {
            FPDF_ANNOTATION annot = FPDFPage_GetAnnot(page, n);
            if (!annot) continue;
            Kept kept;
            unsigned long size = FPDFAnnot_GetStringValue(annot, DATA_KEY, nullptr, 0);      // bytes, with the ending zero
            bool ours = size > 2 && size < (1u << 24);
            if (ours) {
                std::wstring value(size / 2, 0);
                FPDFAnnot_GetStringValue(annot, DATA_KEY, reinterpret_cast<FPDF_WCHAR*>(value.data()), size);
                value.resize(size / 2 - 1);
                ours = decode(value, kept) && unmoved(annot, kept);
            }
            FPDFPage_CloseAnnot(annot);
            if (ours && FPDFPage_RemoveAnnot(page, n)) {
                kept.o.page = i;                // pages may have been merged in before it
                if (kept.o.kind == Kind::Image) kept.o.asset = assetFor(assets, kept.o.asset, std::move(kept.asset));
                found.push_back(std::move(kept.o));
            }
        }
        FPDF_ClosePage(page);
        marks.insert(marks.end(), found.rbegin(), found.rend());        // oldest first, as they were drawn
    }
    if (marks.empty()) return marks;
    Bytes without;
    const bool written = saveCopy(doc, without);
    // loaded again either way: if it could not be written, the marks stay part of the pages
    unload();
    if (written) data = std::move(without);
    if (!load()) return {};
    if (!written) marks.clear();
    return marks;
}
