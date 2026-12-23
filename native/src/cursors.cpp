// The pointer of the draw tool: its own icon, so it shows which tool is in hand.
#include "app.h"
#include <cmath>

// the point of the icon that draws, on its 24 x 24 grid
static D2D1_POINT_2F tipOf(Icon) { return D2D1::Point2F(4, 20); }

static HCURSOR makeCursor(Icon icon, float scale) {
    const int side = (int)std::ceil(32 * scale);
    const float size = 24 * scale, edge = 3 * scale;

    BITMAPINFO info{};
    info.bmiHeader = { sizeof(BITMAPINFOHEADER), side, -side, 1, 32, BI_RGB };
    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP color = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    HCURSOR cursor = nullptr;
    if (color) {
        HGDIOBJ before = SelectObject(dc, color);
        auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        Com<ID2D1DCRenderTarget> target;
        Com<ID2D1SolidColorBrush> ink;
        RECT all{ 0, 0, side, side };
        if (SUCCEEDED(d2dFactory()->CreateDCRenderTarget(&properties, &target)) && SUCCEEDED(target->BindDC(dc, &all))
            && SUCCEEDED(target->CreateSolidColorBrush(ColorF(0xffffff), &ink))) {
            target->BeginDraw();
            target->Clear(ColorF(0, 0));
            const auto corner = D2D1::Point2F(edge, edge);
            strokeIcon(target, ink, icon, corner, size, 4.5f * scale);      // a light rim, to show on dark pages
            ink->SetColor(ColorF(0x111111));
            strokeIcon(target, ink, icon, corner, size, 1.8f * scale);
            if (SUCCEEDED(target->EndDraw())) {
                const D2D1_POINT_2F tip = tipOf(icon);
                HBITMAP mask = CreateBitmap(side, side, 1, 1, nullptr);
                ICONINFO shape{ FALSE, (DWORD)std::lround(edge + tip.x * size / 24), (DWORD)std::lround(edge + tip.y * size / 24), mask, color };
                cursor = (HCURSOR)CreateIconIndirect(&shape);
                DeleteObject(mask);
            }
        }
        SelectObject(dc, before);
        DeleteObject(color);
    }
    DeleteDC(dc);
    return cursor;
}

HCURSOR toolCursor(Icon icon, float scale) {
    static std::map<std::pair<Icon, float>, HCURSOR> made;
    HCURSOR& cursor = made[{ icon, scale }];
    if (!cursor) cursor = makeCursor(icon, scale);
    return cursor ? cursor : LoadCursorW(nullptr, IDC_CROSS);
}
