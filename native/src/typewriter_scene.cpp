// The picture: the rendered layers of the machine, the sheet with what was typed on it, the bars in
// motion and the light over everything. Positions come from typewriter_layout.h.
#include "typewriter.h"
#include <d2d1_1.h>
#include <d2d1effects.h>
#include <cmath>

using namespace tw;
using D2D1::ColorF;
using D2D1::Matrix3x2F;

namespace {

constexpr uint32_t INK = 0x1c1915, BACK = 0x241a12;
constexpr float DESK = 2.6f;                    // as DESK in tools/typewriter/scene.py
constexpr double PRESS_MS = 90;

D2D1_POINT_2F at(const D2D1_RECT_F& r, Spot s) { return { r.left + s.x * (r.right - r.left), r.top + s.y * (r.bottom - r.top) }; }
D2D1_RECT_F slid(const D2D1_RECT_F& r, float by) { return { r.left + by, r.top, r.right + by, r.bottom }; }
float noise(size_t i) { double v = std::sin((double)i * 91.7) * 43758.5; return (float)(v - std::floor(v)); }   // same letter, same unevenness
float ribbonLift(double age) {                  // up with the bar, down just after it
    const double up = RISE + HOLD + 45;
    return age < up ? (float)std::pow(std::sin(3.14159265 * std::max(0.0, age) / up), .6) : 0;
}

// where everything goes in a window of one size
struct View {
    D2D1_RECT_F machine;                        // the whole picture the layers are drawn in
    float scale, lineY, end, left, top, slide, printX, caretLeft;
    Matrix3x2F sheet() const { return Matrix3x2F::Scale(scale, scale) * Matrix3x2F::Translation(left, top); }
};

View lookAt(bool zoomed, float W, float H, float caretX, float caretTop) {
    View v{};
    if (zoomed) {
        float w = std::max(W, H * CLOSE_W / CLOSE_H), h = w * CLOSE_H / CLOSE_W;
        float x = (W - w) / 2, y = std::min(0.0f, (H - h) * .45f);
        v.machine = { x, y, x + w, y + h };
        v.scale = w * .7f / SHEET_W;
        v.lineY = y + CLOSE_PRINT * h + 9 * v.scale;
        v.end = y + CLOSE_SHEET_END * h;
    } else {
        float w = std::min({ W * .98f, H * .8f * OPEN_W / OPEN_H, 1400.0f }), h = w * OPEN_H / OPEN_W;
        float x = (W - w) / 2, y = H - h;
        v.machine = { x, y, x + w, H };
        v.scale = w * .66f / SHEET_W;
        v.lineY = y + OPEN_PRINT * h + 9 * v.scale;
        v.end = y + OPEN_SHEET_END * h;
    }
    v.printX = W / 2;                           // the print point stays put and the carriage slides under it
    v.left = v.printX - caretX * v.scale;
    v.top = v.lineY - caretTop * v.scale;
    v.slide = v.left - (W - SHEET_W * v.scale) / 2;
    return v;
}

}

struct Typewriter::Scene {
    ID2D1RenderTarget* owner = nullptr;
    float W = 0, H = 0;
    bool zoomed = false;
    ID2D1BitmapRenderTarget* canvas = nullptr;  // the picture before the light
    ID2D1SolidColorBrush* brush = nullptr;
    ID2D1Bitmap* light = nullptr;
    bool lightAmbient = false;
    std::map<std::wstring, ID2D1Bitmap*> pictures;

    ~Scene() {
        for (auto& p : pictures) release(p.second);
        release(light);
        release(brush);
        release(canvas);
    }

    // a picture, decoded no larger than it is shown
    ID2D1Bitmap* picture(const std::wstring& name, float shownWide = 0) {
        auto found = pictures.find(name);
        if (found != pictures.end()) return found->second;
        Bytes data;
        Image img;
        ID2D1Bitmap* bitmap = nullptr;
        float dpi, unused;
        owner->GetDpi(&dpi, &unused);
        int largest = shownWide > 0 ? std::max(64, (int)std::ceil(shownWide * dpi / 96)) : 2400;
        if (readFile(assetFolder() + name, data) && decodeImage(data, img, largest)) bitmap = uploadBitmap(canvas, img);
        return pictures.emplace(name, bitmap).first->second;
    }

    void draw(const std::wstring& name, const D2D1_RECT_F& r, float opacity = 1) {
        if (ID2D1Bitmap* b = picture(name, r.right - r.left)) canvas->DrawBitmap(b, r, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }

    void fill(const D2D1_RECT_F& r, uint32_t color, float alpha = 1) {
        brush->SetColor(ColorF(color, alpha));
        canvas->FillRectangle(r, brush);
    }

    void shade(const D2D1_RECT_F& r, const std::vector<D2D1_GRADIENT_STOP>& stops, ID2D1Geometry* shape = nullptr) {
        Com<ID2D1GradientStopCollection> collection;
        Com<ID2D1LinearGradientBrush> gradient;
        if (FAILED(canvas->CreateGradientStopCollection(stops.data(), (UINT32)stops.size(), &collection))
            || FAILED(canvas->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({ r.left, r.top }, { r.left, r.bottom }), collection, &gradient))) return;
        if (shape) canvas->FillGeometry(shape, gradient);
        else canvas->FillRectangle(r, gradient);
    }

    // a filled shape through the given corners
    template <class F> ID2D1PathGeometry* path(F&& corners) {
        ID2D1PathGeometry* g = nullptr;
        Com<ID2D1GeometrySink> sink;
        if (FAILED(d2dFactory()->CreatePathGeometry(&g)) || FAILED(g->Open(&sink))) return g;
        corners((ID2D1GeometrySink*)sink);
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        return g;
    }

    /* ----- the sheet ----- */
    void paper(const View& v, const D2D1_RECT_F& area, float round) {
        ID2D1Bitmap* texture = picture(L"paper.jpg");
        Com<ID2D1BitmapBrush> tiles;
        if (!texture || FAILED(canvas->CreateBitmapBrush(texture, D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP), &tiles))) return;
        tiles->SetTransform(v.sheet());
        if (round <= 0) { canvas->FillRectangle(area, tiles); return; }
        const float rx = 70 * v.scale, ry = 34 * v.scale;
        Com<ID2D1PathGeometry> shape;
        shape.p = path([&](ID2D1GeometrySink* s) {
            s->BeginFigure({ area.left, area.bottom }, D2D1_FIGURE_BEGIN_FILLED);
            s->AddLine({ area.left, area.top + ry });
            s->AddArc(D2D1::ArcSegment({ area.left + rx, area.top }, { rx, ry }, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            s->AddLine({ area.right - rx, area.top });
            s->AddArc(D2D1::ArcSegment({ area.right, area.top + ry }, { rx, ry }, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            s->AddLine({ area.right, area.bottom });
        });
        if (!shape.p) return;
        canvas->FillGeometry(shape, tiles);
        shade(area, { { 0, ColorF(0x9a978f, .4f) }, { .12f, ColorF(0xffffff) }, { .3f, ColorF(0xf4f3ee, 0) } }, shape);
    }

    void words(const View& v, const std::vector<Line>& lines, IDWriteTextFormat* format, double typedAge) {
        const Matrix3x2F sheet = v.sheet();
        // only the lines that reach the window
        size_t visible = (size_t)(std::max(0.0f, v.lineY) / (LINE_H * v.scale)) + 3;
        size_t first = lines.size() > visible ? lines.size() - visible : 0;
        for (size_t n = first; n < lines.size(); n++) {
            const Line& line = lines[n];
            const float y = TOP + n * LINE_H;
            Com<IDWriteTextLayout> layout;
            if (FAILED(writeFactory()->CreateTextLayout(line.text.c_str(), (UINT32)line.text.size(), format, 100000, LINE_H, &layout))) continue;
            for (UINT32 i = 0; i < line.text.size(); i++) {
                const bool pair = IS_HIGH_SURROGATE(line.text[i]) && i + 1 < line.text.size();
                if (IS_LOW_SURROGATE(line.text[i])) continue;
                // the newest letter appears as its bar reaches the paper
                if (typedAge < RISE && n + 1 == lines.size() && i + 1 == line.text.size()) continue;
                float x = 0, unused = 0;
                DWRITE_HIT_TEST_METRICS m{};
                layout->HitTestTextPosition(i, FALSE, &x, &unused, &m);
                const size_t k = line.start + i;
                const D2D1_POINT_2F centre{ 60 + x + m.width / 2, y + LINE_H / 2 };
                canvas->SetTransform(Matrix3x2F::Rotation((noise(k + 7) - .5f) * 2.4f, centre)
                    * Matrix3x2F::Translation(0, (noise(k) - .5f) * 1.6f) * sheet);
                brush->SetColor(ColorF(INK, .72f + noise(k + 3) * .28f));
                canvas->DrawText(&line.text[i], pair ? 2 : 1, format, D2D1::RectF(60 + x, y, 60 + x + 60, y + LINE_H), brush);
            }
        }
        const float caretY = TOP + (lines.size() - 1) * LINE_H + 30;
        canvas->SetTransform(sheet);
        fill(D2D1::RectF(v.caretLeft, caretY, v.caretLeft + 12, caretY + 2), INK);
        canvas->SetTransform(Matrix3x2F::Identity());
    }

    /* ----- the whole machine ----- */
    void openView(const View& v, Typewriter& t, const std::vector<Line>& lines, double time) {
        const D2D1_RECT_F& m = v.machine;
        const float w = m.right - m.left, h = m.bottom - m.top, extra = (DESK - 1) / 2;
        draw(L"open\\desk.jpg", { m.left - w * extra, m.top - h * extra, m.right + w * extra, m.bottom + h * extra });
        draw(L"open\\carriage.png", slid(m, v.slide));

        const float right = v.left + SHEET_W * v.scale;
        paper(v, { v.left, std::max(-4.0f, v.top), right, v.end }, 0);
        canvas->PushAxisAlignedClip({ 0, 0, W, v.end }, D2D1_ANTIALIAS_MODE_ALIASED);
        words(v, lines, t.format(), time - t.typedAt);
        canvas->PopAxisAlignedClip();
        const float roll = v.end - (m.top + OPEN_PLATEN_TOP * h) + 14;     // the part of the sheet lying round the roller
        shade({ v.left, v.end - roll, right, v.end }, { { 0, ColorF(0, 0) }, { .3f, ColorF(0xffffff, .19f) }, { .5f, ColorF(0, 0) },
                                                        { .8f, ColorF(0x4a3a2a, .25f) }, { 1, ColorF(0x1a120a, .6f) } });
        draw(L"open\\machine.png", m);
        draw(L"open\\clips.png", slid(m, v.slide));

        // the ribbon and its guide lift with each strike
        const float lift = ribbonLift(time - t.ribbonAt) * h * .032f, band = w * .03f;
        for (int side = 0; side < 2; side++) {
            const D2D1_POINT_2F from = at(m, SPOOL[side]);
            D2D1_POINT_2F to = at(m, RIBBON_GUIDE[side]);
            to.y -= lift;
            Com<ID2D1PathGeometry> shape;
            shape.p = path([&](ID2D1GeometrySink* s) {
                s->BeginFigure({ from.x, from.y - band / 2 }, D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine({ to.x, to.y - band * .32f });
                s->AddLine({ to.x, to.y + band * .32f });
                s->AddLine({ from.x, from.y + band / 2 });
            });
            if (shape.p) shade({ from.x, from.y - band, from.x, from.y + band },
                               { { 0, ColorF(0x2c2523) }, { .5f, ColorF(0x15110f) }, { 1, ColorF(0x090707) } }, shape);
        }
        draw(L"open\\guide.png", { m.left, m.top - lift, m.right, m.bottom - lift });
        openBars(v, t, time);

        draw(L"open\\keys.png", m);
        for (int n = 0; n < (int)std::size(PRESSED); n++) {
            const wchar_t key = PRESSED[n].key;
            auto held = t.lifted.find(key);
            if (!t.pressed.count(key) && !(held != t.lifted.end() && time - held->second < PRESS_MS)) continue;
            const Area& a = PRESSED[n].at;
            draw(L"open\\down\\" + std::to_wstring(n) + L".png",
                 { m.left + a.x * w, m.top + a.y * h, m.left + (a.x + a.w) * w, m.top + (a.y + a.h) * h });
        }
    }

    // one typebar, "way" of the way from its rest to the paper
    void openBar(const D2D1_RECT_F& m, int i, float way, float alpha) {
        ID2D1Bitmap* bar = picture(L"typebar.png");
        if (!bar) return;
        const int steps = BAR_STEPS - 1, k = std::min(steps - 1, (int)(way * steps));
        const float f = way * steps - k;
        const D2D1_POINT_2F pivot = at(m, FAN[i][0]), a = at(m, FAN[i][k + 1]), b = at(m, FAN[i][k + 2]);
        const float dx = a.x + (b.x - a.x) * f - pivot.x, dy = a.y + (b.y - a.y) * f - pivot.y;
        const float length = std::hypot(dx, dy), width = (m.right - m.left) * .023f * (1 + .25f * way);
        canvas->SetTransform(Matrix3x2F::Rotation(std::atan2(dx, -dy) * 57.29578f, pivot));
        canvas->DrawBitmap(bar, { pivot.x - width / 2, pivot.y - length, pivot.x + width / 2, pivot.y }, alpha);
        canvas->SetTransform(Matrix3x2F::Identity());
    }

    void openBars(const View& v, Typewriter& t, double time) {
        std::vector<std::pair<float, int>> order;
        for (int i = 0; i < BARS; i++) {
            auto found = t.struck.find(OPEN_BARS[i]);
            order.push_back({ found == t.struck.end() ? 0.0f : swing(time - found->second), i });
        }
        std::stable_sort(order.begin(), order.end(), [](auto& a, auto& b) { return a.first < b.first; });
        for (auto [way, i] : order) {
            auto found = t.struck.find(OPEN_BARS[i]);
            if (found != t.struck.end() && time - found->second < RISE + HOLD + FALL)      // motion blur
                for (auto [lag, alpha] : { std::pair{ 24.0, .16f }, std::pair{ 12.0, .32f } })
                    openBar(v.machine, i, swing(time - found->second - lag), alpha);
            openBar(v.machine, i, way, 1);
        }
    }

    /* ----- close up ----- */
    void closeView(const View& v, Typewriter& t, const std::vector<Line>& lines, double time) {
        const D2D1_RECT_F& m = v.machine;
        const float w = m.right - m.left, h = m.bottom - m.top;
        draw(L"close\\back.jpg", m);
        draw(L"close\\carriage.png", slid(m, v.slide));

        const float tall = std::min(v.lineY - 8, h * .37f);       // paper standing above the line
        const D2D1_RECT_F sheet{ v.left, v.lineY - tall, v.left + SHEET_W * v.scale, v.end };
        paper(v, sheet, 1);
        canvas->PushAxisAlignedClip(sheet, D2D1_ANTIALIAS_MODE_ALIASED);
        words(v, lines, t.format(), time - t.typedAt);
        canvas->PopAxisAlignedClip();
        const float fold = v.lineY - tall * .52f;
        shade({ sheet.left, fold - 7, sheet.right, fold }, { { 0, ColorF(0, 0) }, { 1, ColorF(0, .25f) } });
        fill({ sheet.left, fold, sheet.right, fold + 2 }, 0xffffff);
        draw(L"close\\clips.png", slid(m, v.slide));
        draw(L"close\\machine.png", m);

        // far bars first, so the nearer ones at the front of the basket lie over them; flying ones last
        std::vector<int> order(BARS);
        for (int i = 0; i < BARS; i++) order[i] = i;
        std::sort(order.begin(), order.end(), [](int a, int b) {
            return CLOSE_SPRITES[a][0].y + CLOSE_SPRITES[a][0].h < CLOSE_SPRITES[b][0].y + CLOSE_SPRITES[b][0].h;
        });
        auto sprite = [&](int i, float way, float alpha) {
            static const float frames[CLOSE_FRAMES] = { 0, .4f, .75f, 1 };
            int k = 0;
            for (int f = 1; f < CLOSE_FRAMES; f++) if (std::fabs(frames[f] - way) < std::fabs(frames[k] - way)) k = f;
            const Area& a = CLOSE_SPRITES[i][k];
            draw(L"close\\bar\\" + std::to_wstring(i) + L"-" + std::to_wstring(k) + L".png",
                 { m.left + a.x * w, m.top + a.y * h, m.left + (a.x + a.w) * w, m.top + (a.y + a.h) * h }, alpha);
        };
        std::vector<std::pair<int, double>> flying;
        for (int i : order) {
            auto found = t.struck.find(CLOSE_BARS[i]);
            if (found != t.struck.end() && time - found->second < RISE + HOLD + FALL) flying.push_back({ i, time - found->second });
            else sprite(i, 0, 1);
        }
        const float lift = ribbonLift(time - t.ribbonAt) * h * .022f;
        draw(L"close\\guide.png", { m.left, m.top - lift, m.right, m.bottom - lift });
        for (auto [i, age] : flying) {
            sprite(i, swing(age - 24), .2f);
            sprite(i, swing(age - 12), .4f);
            sprite(i, swing(age), 1);
        }
    }

    // the light is multiplied over the picture, which needs the newer Direct2D of Windows 8 and later
    void present(ID2D1RenderTarget* target) {
        Com<ID2D1Bitmap> scene;
        Com<ID2D1DeviceContext> dc;
        Com<ID2D1Effect> stretch, multiply;
        if (FAILED(canvas->GetBitmap(&scene))) return;
        if (light && SUCCEEDED(target->QueryInterface(__uuidof(ID2D1DeviceContext), reinterpret_cast<void**>(&dc)))
            && SUCCEEDED(dc->CreateEffect(CLSID_D2D12DAffineTransform, &stretch)) && SUCCEEDED(dc->CreateEffect(CLSID_D2D1Blend, &multiply))) {
            const D2D1_SIZE_F made = light->GetSize();
            stretch->SetInput(0, light);
            stretch->SetValue(D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX, Matrix3x2F::Scale(W / made.width, H / made.height));
            multiply->SetInput(0, scene);
            multiply->SetInputEffect(1, stretch);
            multiply->SetValue(D2D1_BLEND_PROP_MODE, D2D1_BLEND_MODE_MULTIPLY);
            dc->DrawImage(multiply);
        } else target->DrawBitmap(scene, D2D1::RectF(0, 0, W, H));
    }
};

bool Typewriter::paint(ID2D1RenderTarget* target, float width, float height) {
    if (!scene || scene->owner != target || scene->W != width || scene->H != height || scene->zoomed != zoomed) {
        scene = std::make_shared<Scene>();
        scene->owner = target;
        scene->W = width;
        scene->H = height;
        scene->zoomed = zoomed;
        if (FAILED(target->CreateCompatibleRenderTarget(D2D1::SizeF(width, height), &scene->canvas))
            || FAILED(scene->canvas->CreateSolidColorBrush(ColorF(0), &scene->brush))) { scene.reset(); return false; }
    }
    Scene& s = *scene;
    const double time = now();
    const std::vector<Line> text_ = lines();
    const float end = widthOf(text_.back().text);
    const float caretTop = TOP + (text_.size() - 1) * LINE_H + 30;
    View v = lookAt(zoomed, width, height, 60 + end + 6, caretTop);
    v.caretLeft = 60 + end;

    s.canvas->BeginDraw();
    s.canvas->Clear(ColorF(BACK));
    if (zoomed) s.closeView(v, *this, text_, time);
    else s.openView(v, *this, text_, time);
    s.canvas->EndDraw();

    if (!s.light || s.lightAmbient != ambient) {
        release(s.light);
        const float reach = (v.machine.right - v.machine.left) * (zoomed ? .75f : 1);
        float dpiX, dpiY;
        target->GetDpi(&dpiX, &dpiY);                // the effects only agree with a bitmap of the same dpi
        Image map = lightMap(std::max(1, (int)width / 6), std::max(1, (int)height / 6), width, height, v.printX, v.lineY - 12 * v.scale, reach, ambient);
        target->CreateBitmap(D2D1::SizeU(map.w, map.h), map.px.data(), map.w * 4,
            D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpiX, dpiY), &s.light);
        s.lightAmbient = ambient;
    }
    s.present(target);

    // whatever moved in this frame needs one more, to be drawn at rest
    const bool moving = !struck.empty() || !lifted.empty() || time - typedAt < RISE + HOLD + FALL;
    // forget what has finished moving
    for (auto it = struck.begin(); it != struck.end();) it = time - it->second > RISE + HOLD + FALL + 60 ? struck.erase(it) : std::next(it);
    for (auto it = lifted.begin(); it != lifted.end();) it = time - it->second > PRESS_MS ? lifted.erase(it) : std::next(it);
    return moving;
}

void Typewriter::drop() { scene.reset(); }
