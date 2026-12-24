// The minimal typewriter: a sheet on a dark desk, a rail, and a strike post that travels along it under
// the words, taking a soft beam of light with it. The sheet is centred and rises out of the rail: typing
// begins just under its top edge, and each new line moves it up. All drawn here; only the paper and the
// sounds are files.
#include "typewriter_surface.h"

using namespace tw;
using D2D1::ColorF;
using D2D1::Matrix3x2F;

namespace {

constexpr float PITCH = 25;             // between lines, in the sheet's own units (as the classic's, see typewriter.h)
constexpr double STRIKE_MS = 120;
constexpr float EDGE = .1f;             // the sheet's margins, as a part of a line

}

struct Typewriter::Minimal : Surface {
    float slide = -1, roll = -1;        // where the post and the words are on their way to the newest letter
    float lit = -1, glow = 0, cone = 0, soft = 0;   // the post's place and the beam when the light was last worked out
    double seen = 0;

    float line = 0;                     // a full line's width, in sheet units

    float size() const { return std::max(12.0f, std::min({ 36.0f, W * .6f * 21 / line, H / 18 })); }
    float scale() const { return size() / 21; }                     // of the sheet on screen
    float left() const { return (W - line * scale()) / 2; }         // where a line starts
    D2D1_POINT_2F spot() const { return { left() + std::max(0.0f, slide) * scale(), H * .6f }; }    // where the next letter lands
    float railY() const { return spot().y + size() * 1.15f; }
    float firstLine() const { return spot().y - size() * 1.95f - std::max(0.0f, roll) * scale(); }    // its top, on screen
    D2D1_RECT_F sheet() const {                                     // the part of it above the rail
        const float margin = line * EDGE * scale();
        return { left() - margin, firstLine() - margin, W - left() + margin, railY() };
    }

    void relight(float strength, float degrees, float blur) {
        const D2D1_POINT_2F at = spot();
        if (std::fabs(at.x - lit) < 1 && glow == strength && cone == degrees && soft == blur) return;
        lit = at.x;
        glow = strength;
        cone = degrees;
        soft = blur;
        setLight(beamMap(std::max(1, (int)W / 4), std::max(1, (int)H / 4), W, H, at.x, at.y, size(), glow, cone, soft));
    }

    void round(const D2D1_RECT_F& r, float radius, uint32_t color, float alpha, ID2D1RenderTarget* to, ID2D1SolidColorBrush* ink) {
        ink->SetColor(ColorF(color, alpha));
        to->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), ink);
    }

    void paper() {
        canvas->Clear(ColorF(0x4a4741));                            // the desk
        const D2D1_RECT_F s = sheet();
        for (int i = 1; i <= 24; i++) {     // the sheet's shadow on it: wide and faint, so it draws no outline
            const float spread = size() * .07f * i;
            round({ s.left - spread, s.top - spread * .5f, s.right + spread, s.bottom + spread }, spread, 0x000000, .012f, canvas, brush);
        }
        fill(s, 0xf4f3ee);
        ID2D1Bitmap* texture = picture(assetFolder() + L"paper.jpg");
        Com<ID2D1BitmapBrush> tiles;
        if (texture && SUCCEEDED(canvas->CreateBitmapBrush(texture,
                D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP), &tiles))) {
            tiles->SetTransform(Matrix3x2F::Translation(s.left, s.top));      // the grain moves with the sheet
            canvas->FillRectangle(s, tiles);
        }
        fill(s, 0x000000, .11f);
        const float wide = s.right - s.left, tall = std::max(1.0f, H);
        canvas->PushAxisAlignedClip(s, D2D1_ANTIALIAS_MODE_ALIASED);
        for (int i = 0, n = (int)(wide * tall / 400); i < n; i++) {      // fibres, repeating down the sheet
            const float x = s.left + noise(i + 1) * wide;
            float y = s.top + noise(i + 2) * tall;
            if (y < 0) y += std::ceil(-y / tall) * tall;
            fill({ x, y, x + 1.2f, y + 1.2f }, noise(i) > .5f ? 0x000000 : 0xffffff, .12f);
        }
        canvas->PopAxisAlignedClip();
    }

    void words(const std::vector<Line>& lines, IDWriteTextFormat* format, double typedAge) {
        const float k = scale();
        const D2D1_POINT_2F at = spot();
        const Matrix3x2F sheet = Matrix3x2F::Scale(k, k) * Matrix3x2F::Translation(left(), firstLine());
        const size_t visible = (size_t)(at.y / (PITCH * k)) + 2;
        // a typewriter joins no letters, and each one is placed and drawn by itself
        Com<IDWriteTypography> apart;
        if (SUCCEEDED(writeFactory()->CreateTypography(&apart)))
            apart->AddFontFeature({ DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES, 0 });
        for (size_t n = lines.size() > visible ? lines.size() - visible : 0; n < lines.size(); n++) {
            const Line& line = lines[n];
            const float y = n * PITCH;
            Com<IDWriteTextLayout> layout;
            if (FAILED(writeFactory()->CreateTextLayout(line.text.c_str(), (UINT32)line.text.size(), format, 100000, PITCH, &layout))) continue;
            if (apart) layout->SetTypography(apart, { 0, (UINT32)line.text.size() });
            for (UINT32 i = 0; i < line.text.size(); i++) {
                const bool pair = IS_HIGH_SURROGATE(line.text[i]) && i + 1 < line.text.size();
                if (IS_LOW_SURROGATE(line.text[i])) continue;
                const bool newest = n + 1 == lines.size() && i + 1 == line.text.size();
                if (newest && typedAge < STRIKE_MS / 2) continue;       // it appears as the post reaches the paper
                float x = 0, unused = 0;
                DWRITE_HIT_TEST_METRICS m{};
                layout->HitTestTextPosition(i, FALSE, &x, &unused, &m);
                const size_t c = line.start + i;
                const D2D1_POINT_2F centre{ x + m.width / 2, y + PITCH / 2 };
                canvas->SetTransform(Matrix3x2F::Rotation((noise(c + 7) - .5f) * 2.4f, centre)
                    * Matrix3x2F::Translation(0, (noise(c) - .5f) * 1.6f) * sheet);
                // struck twice, a hair apart: the heavy, uneven ink of a worn ribbon
                for (auto [shift, alpha] : { std::pair{ .5f, .45f }, std::pair{ 0.0f, .82f + noise(c + 3) * .18f } }) {
                    brush->SetColor(ColorF(INK, alpha));
                    canvas->DrawText(&line.text[i], pair ? 2 : 1, format, D2D1::RectF(x + shift, y, x + shift + 60, y + PITCH), brush);
                }
            }
        }
        canvas->SetTransform(Matrix3x2F::Identity());
    }

    // drawn after the light, straight onto the window
    void rail(ID2D1RenderTarget* to, bool sound, bool nearEnd, double typedAge) {
        Com<ID2D1SolidColorBrush> ink;
        if (FAILED(to->CreateSolidColorBrush(ColorF(0), &ink))) return;
        const float u = size(), x = spot().x, ry = railY();
        const float w = u * 4, h = u * 1.6f;

        // soft shadows under the rail and the carrier: faint shapes, each a little larger than the last
        for (int i = 1; i <= 8; i++) {
            const float spread = u * .045f * i, down = u * .25f;
            round({ 0, ry - u * .3f + down, W, ry + u * .3f + spread }, 0, 0x000000, .07f, to, ink);
            round({ x - w / 2 - spread / 2, ry - h / 2 + down, x + w / 2 + spread / 2, ry + h / 2 + spread }, h / 2 + spread / 2, 0x000000, .07f, to, ink);
        }
        round({ 0, ry - u * .3f, W, ry + u * .3f }, 0, 0x0b0b0a, 1, to, ink);
        round({ 0, ry - u * .3f, W, ry - u * .1f }, 0, 0x2a2926, 1, to, ink);
        round({ x - w / 2, ry - h / 2, x + w / 2, ry + h / 2 }, h / 2, 0x34322d, 1, to, ink);

        const uint32_t lamps[] = { sound ? 0x7fc462u : 0x1a1a18u, nearEnd ? 0xe8902cu : 0x1a1a18u, 0x1a1a18u };
        for (int i = 0; i < 3; i++) {
            ink->SetColor(ColorF(lamps[i]));
            to->FillEllipse(D2D1::Ellipse({ x - w * .34f + i * u * .42f, ry }, u * .11f, u * .11f), ink);
        }

        const float hit = typedAge < STRIKE_MS ? (float)std::sin(3.14159265 * typedAge / STRIKE_MS) : 0;   // the post jumps up to the paper
        const float top = spot().y - u * .85f - hit * u * .5f;
        round({ x - u * .09f, top, x + u * .09f, ry - h / 2 + 2 }, 0, 0x12110f, 1, to, ink);
        round({ x - u * .5f, top - u * .16f, x + u * .5f, top + u * .08f }, 0, 0x12110f, 1, to, ink);
        round({ x - u * .5f, ry - h / 2 - u * .06f, x + u * .5f, ry - h / 2 + u * .02f }, 0, 0xc9a45a, 1, to, ink);
    }
};

bool Typewriter::paintMinimal(ID2D1RenderTarget* target, float width, float height) {
    if (!minimal || !minimal->fits(target, width, height) || minimal->line != lineWidth()) {
        minimal = std::make_shared<Minimal>();
        minimal->line = lineWidth();
        if (!minimal->create(target, width, height)) { minimal.reset(); return false; }
    }
    Minimal& m = *minimal;
    const double time = now(), typedAge = time - typedAt;
    const std::vector<Line> all = lines();

    // the post eases to under the newest letter, and the words up to its line
    const float wantSlide = widthOf(all.back().text), wantRoll = (all.size() - 1) * PITCH;
    const float step = 1 - (float)std::exp(-(time - m.seen) / 45);
    m.seen = time;
    m.slide = m.slide < 0 ? wantSlide : m.slide + (wantSlide - m.slide) * step;
    m.roll = m.roll < 0 ? wantRoll : m.roll + (wantRoll - m.roll) * step;
    const bool sliding = std::fabs(wantSlide - m.slide) > .3f || std::fabs(wantRoll - m.roll) > .3f;
    if (!sliding) { m.slide = wantSlide; m.roll = wantRoll; }

    m.relight(glow, cone, soft);
    m.canvas->BeginDraw();
    m.paper();
    m.words(all, format(), typedAge);
    m.canvas->EndDraw();
    m.present(target);
    m.rail(target, !muted, rang, typedAge);

    // nothing here swings or is seen held down
    struck.clear();
    lifted.clear();
    return sliding || typedAge < STRIKE_MS + 20;
}
