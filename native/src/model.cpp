#include "model.h"
#include <cmath>

const Font& fontOf(int index) {
    static const Font fonts[FONT_COUNT] = {
        { L"Sans", L"Arial", 0.947f, "Helvetica", "Helvetica-Bold" },
        { L"Serif", L"Times New Roman", 0.937f, "Times-Roman", "Times-Bold" },
        { L"Mono", L"Courier New", 0.866f, "Courier", "Courier-Bold" },
    };
    return fonts[index >= 0 && index < FONT_COUNT ? index : 0];
}

void smoothPath(const std::vector<Pt>& p, Pt& start, std::vector<Curve>& out) {
    out.clear();
    if (p.empty()) return;
    start = p[0];
    auto line = [&](Pt from, Pt to) {
        out.push_back({ { from.x + (to.x - from.x) / 3, from.y + (to.y - from.y) / 3 },
                        { from.x + (to.x - from.x) * 2 / 3, from.y + (to.y - from.y) * 2 / 3 }, to });
    };
    if (p.size() < 3) {
        line(p[0], { p.back().x + 0.01f, p.back().y });
        return;
    }
    Pt at = p[0];
    for (size_t i = 1; i + 1 < p.size(); i++) {
        Pt q = p[i], end{ (p[i].x + p[i + 1].x) / 2, (p[i].y + p[i + 1].y) / 2 };
        out.push_back({ { at.x + (q.x - at.x) * 2 / 3, at.y + (q.y - at.y) * 2 / 3 },
                        { end.x + (q.x - end.x) * 2 / 3, end.y + (q.y - end.y) * 2 / 3 }, end });
        at = end;
    }
    line(at, p.back());
}

std::vector<Pt> placedPoints(const Obj& o) {
    float kx = o.bw ? o.w / o.bw : 1, ky = o.bh ? o.h / o.bh : 1;
    std::vector<Pt> out;
    out.reserve(o.points.size());
    for (auto q : o.points) out.push_back({ o.x + q.x * kx, o.y + q.y * ky });
    return out;
}

float drawnWidth(const Obj& o) {
    return o.width * (o.bw && o.bh ? std::sqrt((o.w / o.bw) * (o.h / o.bh)) : 1);
}

IDWriteTextLayout* textLayout(const std::wstring& text, int font, float size, bool bold) {
    const Font& f = fontOf(font);
    Com<IDWriteTextFormat> format;
    if (FAILED(writeFactory()->CreateTextFormat(f.screen, nullptr, bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &format))) return nullptr;
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, LINE * size, f.baseline * size);
    IDWriteTextLayout* layout = nullptr;
    writeFactory()->CreateTextLayout(text.c_str(), (UINT32)text.size(), format, 100000.0f, 100000.0f, &layout);
    if (!layout) return nullptr;
    // size the box to the text, so right-to-left lines start at the left edge as well
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    layout->SetMaxWidth(std::max(1.0f, std::ceil(m.widthIncludingTrailingWhitespace)));
    return layout;
}

void textBox(const Obj& o, float& w, float& h) {
    Com<IDWriteTextLayout> layout;
    layout.p = textLayout(o.text, o.font, o.size, o.bold);
    DWRITE_TEXT_METRICS m{};
    if (layout) layout->GetMetrics(&m);
    w = std::max(4.0f, m.widthIncludingTrailingWhitespace);
    h = std::max(LINE * o.size, m.height);
}

bool renderText(const Obj& o, float scale, Image& out) {
    float w, h;
    textBox(o, w, h);
    scale = std::min(scale, 4096.0f / std::max(w, h));
    out.w = std::max(1, (int)std::ceil(w * scale));
    out.h = std::max(1, (int)std::ceil(h * scale));
    Com<IWICBitmap> bitmap;
    Com<ID2D1RenderTarget> target;
    Com<ID2D1SolidColorBrush> brush;
    Com<IDWriteTextLayout> layout;
    if (FAILED(wicFactory()->CreateBitmap(out.w, out.h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap))) return false;
    auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    if (FAILED(d2dFactory()->CreateWicBitmapRenderTarget(bitmap, props, &target))
        || FAILED(target->CreateSolidColorBrush(D2D1::ColorF(o.color), &brush))) return false;
    layout.p = textLayout(o.text, o.font, o.size, o.bold);
    if (!layout) return false;
    target->BeginDraw();
    target->Clear(D2D1::ColorF(0, 0.0f));
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    target->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
    target->DrawTextLayout(D2D1::Point2F(0, 0), layout, brush, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    if (FAILED(target->EndDraw())) return false;
    out.px.resize((size_t)out.w * out.h * 4);
    if (FAILED(bitmap->CopyPixels(nullptr, out.w * 4, (UINT)out.px.size(), out.px.data()))) return false;
    for (size_t i = 0; i < out.px.size(); i += 4) {
        int a = out.px[i + 3];
        if (a && a < 255) for (int c = 0; c < 3; c++) out.px[i + c] = (uint8_t)std::min(255, out.px[i + c] * 255 / a);
    }
    return true;
}

void writeObjects(Writer& out, const std::vector<Obj>& objects) {
    out.value((uint32_t)objects.size());
    for (const Obj& o : objects) {
        out.value(o.id); out.value(o.kind); out.value(o.page);
        out.value(o.x); out.value(o.y); out.value(o.w); out.value(o.h);
        out.str(o.text); out.value(o.font); out.value(o.size); out.value(o.bold);
        out.value(o.color); out.value(o.width); out.value(o.bw); out.value(o.bh); out.value(o.highlight);
        out.value((uint32_t)o.points.size());
        out.raw(o.points.data(), o.points.size() * sizeof(Pt));
        out.value(o.asset);
    }
}

std::vector<Obj> readObjects(Reader& in) {
    std::vector<Obj> objects;
    size_t n = in.count(40);
    for (size_t i = 0; i < n && in.ok; i++) {
        Obj o;
        o.id = in.value<int32_t>(); o.kind = in.value<Kind>(); o.page = in.value<int32_t>();
        o.x = in.value<float>(); o.y = in.value<float>(); o.w = in.value<float>(); o.h = in.value<float>();
        o.text = in.str(); o.font = in.value<int32_t>(); o.size = in.value<float>(); o.bold = in.value<bool>();
        o.color = in.value<uint32_t>(); o.width = in.value<float>(); o.bw = in.value<float>(); o.bh = in.value<float>();
        o.highlight = in.value<bool>();
        o.points.resize(in.count(sizeof(Pt)));
        in.raw(o.points.data(), o.points.size() * sizeof(Pt));
        o.asset = in.value<int32_t>();
        if (in.ok) objects.push_back(std::move(o));
    }
    return objects;
}
