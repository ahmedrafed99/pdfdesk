#include "typewriter_surface.h"
#include <d2d1_1.h>
#include <d2d1effects.h>

using D2D1::Matrix3x2F;

namespace tw {

Surface::~Surface() {
    for (auto& p : pictures) release(p.second);
    release(light);
    release(brush);
    release(canvas);
}

bool Surface::create(ID2D1RenderTarget* target, float width, float height) {
    owner = target;
    W = width;
    H = height;
    return SUCCEEDED(target->CreateCompatibleRenderTarget(D2D1::SizeF(width, height), &canvas))
        && SUCCEEDED(canvas->CreateSolidColorBrush(D2D1::ColorF(0), &brush));
}

ID2D1Bitmap* Surface::picture(const std::wstring& path, float shownWide) {
    auto found = pictures.find(path);
    if (found != pictures.end()) return found->second;
    Bytes data;
    Image img;
    ID2D1Bitmap* bitmap = nullptr;
    float dpi, unused;
    owner->GetDpi(&dpi, &unused);
    int largest = shownWide > 0 ? std::max(64, (int)std::ceil(shownWide * dpi / 96)) : 2400;
    if (readFile(path, data) && decodeImage(data, img, largest)) bitmap = uploadBitmap(canvas, img);
    return pictures.emplace(path, bitmap).first->second;
}

void Surface::fill(const D2D1_RECT_F& r, uint32_t color, float alpha) {
    brush->SetColor(D2D1::ColorF(color, alpha));
    canvas->FillRectangle(r, brush);
}

void Surface::setLight(const Image& map) {
    release(light);
    float dpiX, dpiY;
    owner->GetDpi(&dpiX, &dpiY);                // the effects only agree with a bitmap of the same dpi
    owner->CreateBitmap(D2D1::SizeU(map.w, map.h), map.px.data(), map.w * 4,
        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpiX, dpiY), &light);
}

// the light is multiplied over the picture, which needs the newer Direct2D of Windows 8 and later
void Surface::present(ID2D1RenderTarget* target) {
    Com<ID2D1Bitmap> scene;
    Com<ID2D1DeviceContext> dc;
    Com<ID2D1Effect> stretch, multiply;
    if (FAILED(canvas->GetBitmap(&scene))) return;
    if (light && SUCCEEDED(target->QueryInterface(__uuidof(ID2D1DeviceContext), reinterpret_cast<void**>(&dc)))
        && SUCCEEDED(dc->CreateEffect(CLSID_D2D12DAffineTransform, &stretch)) && SUCCEEDED(dc->CreateEffect(CLSID_D2D1Blend, &multiply))) {
        const D2D1_SIZE_F made = light->GetSize();
        stretch->SetInput(0, light);
        stretch->SetValue(D2D1_2DAFFINETRANSFORM_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);    // or the edges fade out
        stretch->SetValue(D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX, Matrix3x2F::Scale(W / made.width, H / made.height));
        multiply->SetInput(0, scene);
        multiply->SetInputEffect(1, stretch);
        multiply->SetValue(D2D1_BLEND_PROP_MODE, D2D1_BLEND_MODE_MULTIPLY);
        dc->DrawImage(multiply);
    } else target->DrawBitmap(scene, D2D1::RectF(0, 0, W, H));
}

}
