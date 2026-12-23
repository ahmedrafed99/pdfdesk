// The lamps, out of sight. The classic's is a soft fan of light opening upward from the letter being typed, or an even
// light over the whole desk. Worked out small, as they have no sharp edges, and multiplied over the picture.
#include "typewriter_surface.h"

namespace tw {

namespace {

struct Rgb { float r = 0, g = 0, b = 0; };
struct Stop { float at; uint32_t color; };

Rgb rgb(uint32_t c) { return { (float)((c >> 16) & 255), (float)((c >> 8) & 255), (float)(c & 255) }; }
Rgb mix(Rgb a, Rgb b, float t) { return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t }; }

// the colour at "t" of a gradient; black adds nothing, so a fade to black is a fade out
template <size_t N> Rgb along(const Stop (&stops)[N], float t) {
    if (t <= stops[0].at) return rgb(stops[0].color);
    for (size_t i = 1; i < N; i++)
        if (t < stops[i].at) return mix(rgb(stops[i - 1].color), rgb(stops[i].color), (t - stops[i - 1].at) / (stops[i].at - stops[i - 1].at));
    return rgb(stops[N - 1].color);
}

void add(Rgb& to, Rgb light, float amount = 1) {
    to.r += light.r * amount;
    to.g += light.g * amount;
    to.b += light.b * amount;
}

// a map of the given size, each point lit by "shade(x, y)" in screen units
template <class F> Image lit(int w, int h, float screenW, float screenH, F&& shade) {
    Image out;
    out.w = w;
    out.h = h;
    out.px.resize((size_t)w * h * 4);
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            const Rgb light = shade((i + .5f) * screenW / w, (j + .5f) * screenH / h);
            uint8_t* to = &out.px[((size_t)j * w + i) * 4];
            to[0] = (uint8_t)std::min(255.0f, light.b);
            to[1] = (uint8_t)std::min(255.0f, light.g);
            to[2] = (uint8_t)std::min(255.0f, light.r);
            to[3] = 255;
        }
    return out;
}

// 1 well inside an edge, 0 well outside it, soft over twice "blur"
float inside(float outside, float blur) {
    const float cover = std::max(0.0f, std::min(1.0f, .5f - outside / (2 * blur)));
    return cover * cover * (3 - 2 * cover);
}

}

Image lightMap(int w, int h, float screenW, float screenH, float x, float y, float reach, bool ambient) {
    static const Stop room[] = { { 0, 0xfff8ea }, { .45f, 0xeadcc2 }, { 1, 0x8d7f6e } };
    static const Stop spill[] = { { 0, 0x62564a }, { .6f, 0x2e2721 }, { 1, 0 } };    // so the keys can be found
    static const Stop beam[] = { { 0, 0x877a66 }, { .3f, 0x746754 }, { .65f, 0x3a3227 }, { 1, 0 } };
    static const Stop heart[] = { { 0, 0x1c1914 }, { 1, 0 } };      // on the letters being typed: a touch, no hot spot

    const float foot = reach * .045f, rise = y + 100, spread = rise * 1.7f, blur = reach * .056f;
    const float slope = (spread - foot) / (rise + 22), across = 1 / std::sqrt(1 + slope * slope);

    return lit(w, h, screenW, screenH, [&](float px, float py) {
            Rgb light;
            if (ambient) light = along(room, std::hypot(px - x, py - y) / (std::hypot(screenW, screenH) * .75f));
            else {
                light = rgb(0x4c4640);
                add(light, along(spill, std::hypot((px - x) / (reach * .72f), (py - y - reach * .45f) / (reach * .5f))));
                // how far outside the fan this point is, turned into a soft edge
                float up = std::max(0.0f, (y + 22 - py) / (rise + 22));
                float outside = std::max((std::fabs(px - x) - (foot + (spread - foot) * up)) * across, py - (y + 22));
                add(light, along(beam, std::hypot(px - x, py - y) / (reach * .7f)), inside(outside, blur));
                add(light, along(heart, std::hypot((px - x) / (reach * .2f), (py - y + 8) / (reach * .12f))));
            }
        return light;
    });
}

Image beamMap(int w, int h, float screenW, float screenH, float x, float y, float size) {
    static const Stop side[] = { { 0, 0xb0a084 }, { .4f, 0x776a53 }, { 1, 0 } };
    static const Stop middle[] = { { 0, 0xc2b293 }, { .4f, 0x6c604b }, { 1, 0 } };
    static const Stop halo[] = { { 0, 0x5e5646 }, { 1, 0 } };
    constexpr float STRENGTH = .6f, DEGREE = 3.14159265f / 180;
    const float foot = y + size * 1.2f, far_ = std::max(screenW, screenH) * .62f;
    return lit(w, h, screenW, screenH, [&](float px, float py) {
        const float away = std::hypot(px - x, py - foot), angle = std::atan2(px - x, foot - py);
        // one beam, between two angles from straight up
        auto beam = [&](Rgb& to, float from, float upTo, float blur, const Stop (&stops)[3]) {
            const float off = std::max(from * DEGREE - angle, angle - upTo * DEGREE);
            add(to, along(stops, away / far_), inside(off * away, blur) * STRENGTH);
        };
        Rgb light = rgb(0x3c3936);
        beam(light, -66, -18, size * .9f, side);
        beam(light, 18, 66, size * .9f, side);
        beam(light, -40, 40, size * 2.2f, middle);
        add(light, along(halo, std::hypot(px - x, py - y + size) / (size * 6)), STRENGTH);
        return light;
    });
}

}
