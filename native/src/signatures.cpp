// Saved signatures: from a photo (with the paper removed) or drawn with the mouse.
#include "app.h"
#include <cmath>

static std::wstring signDir() { return dataDir(L"signatures"); }

void Window::openSignatures() {
    finishEditing();
    finishRename(true);
    signOpen = true;
    signScroll = 0;
    loadSignatures();
    makeEdit(nameEdit, 0);
    SendMessageW(nameEdit.hwnd, EM_SETLIMITTEXT, 60, 0);
    SendMessageW(nameEdit.hwnd, 0x1501 /* EM_SETCUEBANNER */, TRUE, (LPARAM)L"Name (optional), e.g. Full signature");
    SetFocus(hwnd);
    invalidate();
}

void Window::closeSignatures() {
    signOpen = false;
    for (auto& s : signatures) release(s.bitmap);
    signatures.clear();
    release(signPreview);
    signSource = signResult = {};
    padStrokes.clear();
    if (nameEdit.hwnd) SetWindowTextW(nameEdit.hwnd, L"");
    SetFocus(hwnd);
    invalidate();
}

void Window::loadSignatures() {
    for (auto& s : signatures) release(s.bitmap);
    signatures.clear();
    auto files = listFiles(signDir(), L"*.png");
    std::reverse(files.begin(), files.end());          // newest first
    for (auto& path : files) {
        SignatureFile s;
        s.path = path;
        Bytes data, name;
        if (!readFile(path, data) || !decodeImage(data, s.image, 2400)) continue;
        if (readFile(path.substr(0, path.size() - 4) + L".txt", name)) s.name = wide(std::string(name.begin(), name.end()));
        if (s.name.empty()) s.name = L"Signature";
        signatures.push_back(std::move(s));
    }
}

// turns light paper transparent, judged against the brightness of the paper itself
static void removeBackground(Image& img, float strength) {
    auto lum = [&](size_t i) { return 0.114f * img.px[i] + 0.587f * img.px[i + 1] + 0.299f * img.px[i + 2]; };
    int histogram[256] = {}, opaque = 0;
    for (size_t i = 0; i < img.px.size(); i += 4) {
        if (img.px[i + 3] < 128) continue;
        histogram[clampTo((int)std::lround(lum(i)), 0, 255)]++;
        opaque++;
    }
    int paper = 255, seen = 0;
    while (paper > 0 && (seen += histogram[paper]) < opaque * 0.3) paper--;
    float cut = paper * (0.96f - 0.4f * strength);      // above: transparent
    float solid = cut * 0.75f;                          // below: fully kept
    for (size_t i = 0; i < img.px.size(); i += 4) {
        float a = clampTo((cut - lum(i)) / std::max(1.0f, cut - solid), 0.0f, 1.0f);
        img.px[i + 3] = (uint8_t)std::lround(img.px[i + 3] * a);
    }
}

// crops away fully transparent margins; empty if nothing is left
static Image trimImage(const Image& img) {
    int x0 = img.w, y0 = img.h, x1 = -1, y1 = -1;
    for (int y = 0; y < img.h; y++)
        for (int x = 0; x < img.w; x++)
            if (img.px[((size_t)y * img.w + x) * 4 + 3] > 12) {
                x0 = std::min(x0, x); x1 = std::max(x1, x);
                y0 = std::min(y0, y); y1 = std::max(y1, y);
            }
    Image out;
    if (x1 < 0) return out;
    const int pad = 6;
    x0 = std::max(0, x0 - pad); y0 = std::max(0, y0 - pad);
    x1 = std::min(img.w - 1, x1 + pad); y1 = std::min(img.h - 1, y1 + pad);
    out.w = x1 - x0 + 1;
    out.h = y1 - y0 + 1;
    out.px.resize((size_t)out.w * out.h * 4);
    for (int y = 0; y < out.h; y++)
        memcpy(&out.px[(size_t)y * out.w * 4], &img.px[((size_t)(y + y0) * img.w + x0) * 4], (size_t)out.w * 4);
    return out;
}

static void drawStrokes(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush, const std::vector<std::vector<Pt>>& strokes) {
    Com<ID2D1StrokeStyle> round;
    d2dFactory()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
        D2D1_LINE_JOIN_ROUND), nullptr, 0, &round);
    for (auto& s : strokes) {
        if (s.empty()) continue;
        Com<ID2D1PathGeometry> path;
        Com<ID2D1GeometrySink> sink;
        if (FAILED(d2dFactory()->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) continue;
        Pt start;
        std::vector<Curve> curves;
        smoothPath(s, start, curves);
        sink->BeginFigure({ start.x, start.y }, D2D1_FIGURE_BEGIN_HOLLOW);
        for (auto& c : curves) sink->AddBezier(D2D1::BezierSegment({ c.c1.x, c.c1.y }, { c.c2.x, c.c2.y }, { c.end.x, c.end.y }));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        sink->Close();
        target->DrawGeometry(path, brush, 6, round);
    }
}

constexpr int PAD_W = 1000, PAD_H = 360;

static Image rasterizePad(const std::vector<std::vector<Pt>>& strokes, uint32_t ink) {
    Image out;
    Com<IWICBitmap> bitmap;
    Com<ID2D1RenderTarget> target;
    Com<ID2D1SolidColorBrush> brush;
    auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    if (FAILED(wicFactory()->CreateBitmap(PAD_W, PAD_H, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap))
        || FAILED(d2dFactory()->CreateWicBitmapRenderTarget(bitmap, props, &target))
        || FAILED(target->CreateSolidColorBrush(ColorF(ink), &brush))) return out;
    target->BeginDraw();
    target->Clear(ColorF(0, 0.0f));
    drawStrokes(target, brush, strokes);
    if (FAILED(target->EndDraw())) return out;
    out.w = PAD_W;
    out.h = PAD_H;
    out.px.resize((size_t)PAD_W * PAD_H * 4);
    bitmap->CopyPixels(nullptr, PAD_W * 4, (UINT)out.px.size(), out.px.data());
    for (size_t i = 0; i < out.px.size(); i += 4) {
        int a = out.px[i + 3];
        if (a && a < 255) for (int c = 0; c < 3; c++) out.px[i + c] = (uint8_t)std::min(255, out.px[i + c] * 255 / a);
    }
    return out;
}

void Window::chooseSignatureImage(const std::wstring& path) {
    Bytes data;
    if (!readFile(path, data)) return toast(L"Could not read that image", true);
    std::wstring name = fileName(path);
    auto dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos) name.resize(dot);
    useSignatureFile(data, name);
}

void Window::useSignatureFile(const Bytes& file, const std::wstring& name) {
    Image img;
    if (!decodeImage(file, img, 1400)) return toast(L"This image format is not supported", true);
    signSource = std::move(img);
    signTab = 0;
    if (textIn(nameEdit).empty() && !name.empty()) SetWindowTextW(nameEdit.hwnd, name.substr(0, 60).c_str());
    processSignature();
}

void Window::processSignature() {
    release(signPreview);
    signResult = {};
    if (!signSource.empty()) {
        Image img = signSource;
        if (signClean) removeBackground(img, signStrength / 100);
        signResult = trimImage(img);
    }
    invalidate();
}

void Window::saveSignature() {
    Image img = signTab == 0 ? signResult : trimImage(rasterizePad(padStrokes, padInk));
    if (img.empty()) return;
    std::wstring name = textIn(nameEdit);
    if (name.find_first_not_of(L' ') == std::wstring::npos) name = L"Signature " + std::to_wstring(signatures.size() + 1);
    std::wstring base = signDir() + L"\\" + uniqueId();
    Bytes png;
    std::string text = utf8(name);
    if (!encodeImage(img, false, png) || !writeFileSafe(base + L".png", png.data(), png.size())
        || !writeFileSafe(base + L".txt", text.data(), text.size())) return toast(L"The signature could not be saved", true);
    signSource = signResult = {};
    release(signPreview);
    padStrokes.clear();
    SetWindowTextW(nameEdit.hwnd, L"");
    loadSignatures();
    signScroll = 0;
    toast(L"Signature saved. Click it to place it.");
}

void Window::paintSignatures() {
    const Palette& p = palette();
    hits.clear();
    pageEdit.used = findEdit.used = markEdit.used = false;
    fill({ 0, 0, W, H }, 0x14142a, 0, 0.45f);
    hit({ 0, 0, W, H }, [this](Pt) { closeSignatures(); }, L"", IDC_ARROW);

    float listH = clampTo(H - 32 - 370, 60.0f, 224.0f);
    float height = 370 + listH;
    Box d = box((W - 560) / 2, std::max(8.0f, (H - height) / 2), 560, height);
    fill(d, p.bar, 14);
    stroke(d, p.border, 14);
    hit(d, nullptr, L"", IDC_ARROW);
    float x = d.left + 20, y = d.top + 14;
    label(L"Signatures", box(x, y, 300, 30), p.text, Align::Left, 17, true);
    button(box(d.right - 50, y, 30, 28), L"✕", FLAT, [this] { closeSignatures(); }, L"Close");
    y += 40;

    // saved signatures
    Box list = box(x, y, 520, listH);
    if (signatures.empty()) label(L"No saved signatures yet. Add one below and it will be here next time.", box(x, y, 520, 30), p.muted, Align::Left, 12);
    float rows = (float)((signatures.size() + 3) / 4) * 112;
    signScroll = clampTo(signScroll, 0.0f, std::max(0.0f, rows - listH));
    rt->PushAxisAlignedClip(list, D2D1_ANTIALIAS_MODE_ALIASED);
    bool canPlace = doc && mode == Mode::Edit;
    for (size_t i = 0; i < signatures.size(); i++) {
        SignatureFile& s = signatures[i];
        Box card = box(x + (i % 4) * 129.0f, y + (i / 4) * 112.0f - signScroll, 122, 104);
        if (card.bottom <= list.top || card.top >= list.bottom) continue;
        Box art{ card.left, card.top, card.right, card.top + 76 };
        fill(art, 0xffffff, 8);
        stroke(card, inside(card, mouse) ? p.accent : p.border, 8);
        if (!s.bitmap) s.bitmap = upload(s.image);
        if (s.bitmap) {
            float k = std::min((widthOf(art) - 12) / s.image.w, (heightOf(art) - 12) / s.image.h);
            rt->DrawBitmap(s.bitmap, box((art.left + art.right - s.image.w * k) / 2, (art.top + art.bottom - s.image.h * k) / 2,
                                         s.image.w * k, s.image.h * k));
        }
        Box use{ art.left, std::max(art.top, list.top), art.right, std::min(art.bottom, list.bottom) };
        std::wstring path = s.path;
        if (use.bottom > use.top) hit(use, [this, i, canPlace](Pt) {
            if (!canPlace || i >= signatures.size()) return;
            Bytes png;
            int w = signatures[i].image.w, h = signatures[i].image.h;
            if (!readFile(signatures[i].path, png)) return;
            closeSignatures();
            placeImage(std::move(png), w, h, 0.3f, nullptr, -1);
        }, canPlace ? L"Add to the current page" : L"Open a PDF to place it", canPlace ? IDC_HAND : IDC_ARROW);
        label(s.name, box(card.left + 7, card.top + 78, 62, 24), p.text, Align::Left, 11);
        bool armed = armedKey == path;
        Box del = box(card.right - (armed ? 66.0f : 52.0f), card.top + 79, armed ? 62.0f : 48.0f, 22);
        if (del.top >= list.top && del.bottom <= list.bottom)
            button(del, armed ? L"Really?" : L"Delete", FLAT | SMALL | DANGER, [this, path] {
                if (!confirmTwice(path)) return;
                DeleteFileW(path.c_str());
                DeleteFileW((path.substr(0, path.size() - 4) + L".txt").c_str());
                loadSignatures();
                invalidate();
            });
    }
    scrollbar({ list.right - 2, list.top, list.right + 10, list.bottom }, rows, listH, signScroll);
    rt->PopAxisAlignedClip();
    y += listH + 10;

    // tabs
    static const wchar_t* names[] = { L"Upload image", L"Draw one" };
    for (int t = 0; t < 2; t++) {
        Box b = box(x + t * 124.0f, y, 120, 30);
        bool on = signTab == t;
        label(names[t], b, on ? (settings.dark ? 0xdddddd : p.accent) : p.text, Align::Center, 12.5f, on);
        if (on) fill({ b.left, b.bottom - 2, b.right, b.bottom }, settings.dark ? 0x888888 : p.accent);
        hit(b, [this, t](Pt) { signTab = t; invalidate(); });
    }
    fill(box(x, y + 30, 520, 1), p.border);
    y += 42;

    if (signTab == 0) {
        button(box(x, y, 130, 30), L"Choose image…", 0, [this] {
            auto files = chooseFiles(hwnd, L"Images", L"*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp", false);
            if (!files.empty()) chooseSignatureImage(files[0]);
        });
        Box check = box(x + 144, y + 7, 16, 16);
        fill(check, signClean ? p.accent : p.field, 3);
        stroke(check, p.border, 3);
        if (signClean) label(L"✓", check, p.onAccent, Align::Center, 11, true);
        label(L"Remove paper background", box(x + 166, y, 180, 30), p.text, Align::Left, 12);
        hit(box(x + 144, y, 200, 30), [this](Pt) { signClean = !signClean; processSignature(); });
        if (signClean) {
            label(L"Strength", box(x + 354, y, 56, 30), p.text, Align::Left, 12);
            slider(box(x + 412, y + 4, 108, 22), signStrength, 0, 100, [this](float v, bool) { signStrength = v; processSignature(); });
        }
        Box preview = box(x, y + 40, 520, 148);
        fill(preview, signResult.empty() ? p.field : 0xffffff, 10);
        stroke(preview, p.border, 10, 1, true);
        if (!signResult.empty()) {
            if (!signPreview) signPreview = upload(signResult);
            float k = std::min({ 500.0f / signResult.w, 128.0f / signResult.h, 1.0f });
            if (signPreview) rt->DrawBitmap(signPreview, box((preview.left + preview.right - signResult.w * k) / 2,
                (preview.top + preview.bottom - signResult.h * k) / 2, signResult.w * k, signResult.h * k));
        } else label(signSource.empty() ? L"No image chosen yet. You can also paste or drop one here."
                                        : L"Nothing left. Lower the strength or turn background removal off.", preview, p.muted, Align::Center, 12);
    } else {
        Box pad = box(x + 55, y, 410, 410.0f * PAD_H / PAD_W);
        fill(pad, 0xffffff, 10);
        stroke(pad, p.border, 10, 1, true);
        float k = widthOf(pad) / PAD_W;
        D2D1_MATRIX_3X2_F previous;
        rt->GetTransform(&previous);
        rt->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(pad.left, pad.top));
        brush->SetColor(ColorF(padInk));
        drawStrokes(rt, brush, padStrokes);
        rt->SetTransform(previous);
        hit(pad, [this, pad, k](Pt at) {
            auto local = [pad, k](Pt q) { return Pt{ clampTo((q.x - pad.left) / k, 0.0f, (float)PAD_W), clampTo((q.y - pad.top) / k, 0.0f, (float)PAD_H) }; };
            padStrokes.push_back({ local(at) });
            drag.move = [this, local](Pt q) { if (!padStrokes.empty()) padStrokes.back().push_back(local(q)); };
            drag.up = [](Pt) {};
        }, L"", IDC_CROSS);
        float by = pad.bottom + 10;
        auto ink = [&](float bx, uint32_t color, const wchar_t* text) {
            button(box(bx, by, 90, 26), text, SMALL | (padInk == color ? ACTIVE : 0), [this, color] { padInk = color; invalidate(); });
        };
        ink(x + 55, 0x111111, L"Black ink");
        ink(x + 151, 0x1d3fbf, L"Blue ink");
        button(box(x + 405, by, 60, 26), L"Clear", SMALL, [this] { padStrokes.clear(); invalidate(); });
    }
    y += 198;
    place(nameEdit, box(x, y, 372, 32));
    bool ready = signTab == 0 ? !signResult.empty() : !padStrokes.empty();
    button(box(x + 382, y, 138, 32), L"Save signature", PRIMARY | (ready ? 0 : DISABLED), [this] { saveSignature(); });
}
