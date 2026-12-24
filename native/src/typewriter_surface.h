// What both typewriters are drawn with: a canvas for the picture before the light, the pictures
// loaded so far, and the light multiplied over everything at the end.
#pragma once
#include "typewriter.h"
#include <cmath>
#include <map>

namespace tw {

constexpr uint32_t INK = 0x1c1915;

inline float noise(size_t i) { double v = std::sin((double)i * 91.7) * 43758.5; return (float)(v - std::floor(v)); }   // same letter, same unevenness

struct Surface {
    ID2D1RenderTarget* owner = nullptr;
    float W = 0, H = 0;
    ID2D1BitmapRenderTarget* canvas = nullptr;
    ID2D1SolidColorBrush* brush = nullptr;
    ID2D1Bitmap* light = nullptr;
    std::map<std::wstring, ID2D1Bitmap*> pictures;

    Surface() = default;
    Surface(const Surface&) = delete;
    ~Surface();
    bool create(ID2D1RenderTarget* target, float width, float height);
    bool fits(ID2D1RenderTarget* target, float width, float height) const { return owner == target && W == width && H == height; }
    // a picture from a file, decoded no larger than it is shown
    ID2D1Bitmap* picture(const std::wstring& path, float shownWide = 0);
    void fill(const D2D1_RECT_F& r, uint32_t color, float alpha = 1);
    void setLight(const Image& map);
    void present(ID2D1RenderTarget* target);
};

// white keeps a colour, warm tints it, dark is shadow. The classic's lamp, and the minimal one's beam
Image lightMap(int w, int h, float screenW, float screenH, float printX, float printY, float reach, bool ambient);
Image beamMap(int w, int h, float screenW, float screenH, float printX, float printY, float size, float strength, float degrees, float soft);

}
