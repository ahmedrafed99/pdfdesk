// The looks: colours, the bundled font, how pages and ink are toned, the paper grain, and the panel that picks them.
#include "app.h"
#include <dwrite_3.h>
#include <cmath>

/* ================= Themes ================= */
const Theme& themeAt(int index) {
    //           name            dark   grain  back      bar       border    text      muted     field     hover     accent
    //           accentHover onAccent  page      side      ink       on        mark      edge      well      thumb     select    found     foundAt   toast     toastInk  scrim
    static const Theme themes[THEME_COUNT] = {
        { L"Paper",       false, 44, 0xd9cfbc, 0xefe7d6, 0xd3c6ac, 0x2f271c, 0x857760, 0xf7f1e4, 0xe3d8c1, 0x2f271c,
          0x4a3f2f, 0xf7f0df, 0xf7f0df, 0xe8dfcb, 0x2b241a, 0x2f271c, 0x2f271c, 0x2f271c, 0xe0d5bd, 0x9c8e72, 0x8a6a30, 0xf2c14e, 0xe8761c, 0x2f271c, 0xf7f0df, 0x1f180d },
        { L"Pencil",      false, 34, 0xc9c9c4, 0xe9e9e4, 0xc4c4be, 0x1e1e1d, 0x6c6c67, 0xf1f1ed, 0xdadad4, 0x1e1e1d,
          0x3a3a38, 0xecece7, 0xe6e6e0, 0xdededa, 0x262625, 0x1e1e1d, 0x1e1e1d, 0x1e1e1d, 0xd6d6d0, 0x8b8b85, 0x55554f, 0x8b8b84, 0x3f3f3b, 0x1e1e1d, 0xecece7, 0x1c1c1a },
        { L"Night paper", true,  15, 0x100f0d, 0x1a1815, 0x2e2a24, 0xc9c1b1, 0x80796b, 0x23201c, 0x2a2621, 0xc9c1b1,
          0xded7c8, 0x16140f, 0x1f1d19, 0x151410, 0xc4bcab, 0xc9c1b1, 0xc9c1b1, 0x6a6356, 0x100f0d, 0x3a352c, 0xc9a85a, 0xb89440, 0xe08a2e, 0x2a2621, 0xd6cebd, 0x000000 },
        { L"Black",       true,   0, 0x000000, 0x0d0d0d, 0x242424, 0xb4b4b4, 0x737373, 0x1c1c1c, 0x272727, 0x333333,
          0x404040, 0xeeeeee, 0x161616, 0x0a0a0a, 0xb8b8b8, 0x999999, 0x8ab4f8, 0x555555, 0x000000, 0x2e2e2e, 0x3c6eff, 0xffd50a, 0xff7a00, 0x1c1c1c, 0xcccccc, 0x000000 },
    };
    return themes[index >= 0 && index < THEME_COUNT ? index : 0];
}

const Theme& palette() { return themeAt(settings.theme); }

bool pagesInverted() { return palette().dark && settings.darkPages; }
bool pagesToned() { return !palette().dark || settings.darkPages; }
bool pencilTheme() { return settings.theme == THEME_PENCIL; }

/* ================= Font ================= */
// Literata, built into the exe: for DirectWrite and, for the edit controls, for GDI
IDWriteFontCollection* uiCollection() {
    static IDWriteFontCollection1* collection = [] {
        IDWriteFontCollection1* out = nullptr;
        Com<IDWriteFactory5> factory;
        Com<IDWriteInMemoryFontFileLoader> loader;
        Com<IDWriteFontSetBuilder1> builder;
        Com<IDWriteFontSet> set;
        if (FAILED(writeFactory()->QueryInterface(__uuidof(IDWriteFactory5), reinterpret_cast<void**>(&factory)))
            || FAILED(factory->CreateInMemoryFontFileLoader(&loader)) || FAILED(factory->RegisterFontFileLoader(loader))
            || FAILED(factory->CreateFontSetBuilder(&builder))) return out;
        loader->AddRef();                   // needed as long as the collection
        for (int id = FIRST_FONT_RESOURCE; id <= LAST_FONT_RESOURCE; id++) {
            HRSRC found = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
            HGLOBAL data = found ? LoadResource(nullptr, found) : nullptr;
            void* bytes = data ? LockResource(data) : nullptr;
            if (!bytes) continue;
            DWORD size = SizeofResource(nullptr, found), count = 0;
            AddFontMemResourceEx(bytes, size, nullptr, &count);
            Com<IDWriteFontFile> file;
            // the factory as owner: resources stay in memory, so no copy is made
            if (SUCCEEDED(loader->CreateInMemoryFontFileReference(factory, bytes, size, factory, &file))) builder->AddFontFile(file);
        }
        if (SUCCEEDED(builder->CreateFontSet(&set))) factory->CreateFontCollectionFromFontSet(set, &out);
        return out;
    }();
    return collection;
}

/* ================= Toning ================= */
static int mix(int from, int to, int v) { return from + (to - from) * v / 255; }
static int channel(uint32_t color, int shift) { return (color >> shift) & 255; }

uint32_t blend(uint32_t color, uint32_t with, int by) {
    auto part = [&](int shift) { return mix(channel(color, shift), channel(with, shift), by) << shift; };
    return part(16) | part(8) | part(0);
}

// colours turned over for a dark page with their hue kept: 0 is white paper, 255 black ink
static void invert(int& r, int& g, int& b) {
    float x = 255.0f - r, y = 255.0f - g, z = 255.0f - b;
    auto cut = [](float v) { return (int)(clampTo(v, 0.0f, 255.0f) + 0.5f); };
    r = cut(-0.574f * x + 1.430f * y + 0.144f * z);
    g = cut(0.426f * x + 0.430f * y + 0.144f * z);
    b = cut(0.426f * x + 1.430f * y - 0.856f * z);
}

// a colour of the document as it looks on the page of this theme
static uint32_t toned(uint32_t color) {
    const Theme& t = palette();
    int r = channel(color, 16), g = channel(color, 8), b = channel(color, 0);
    if (pagesInverted()) {
        invert(r, g, b);
        r = mix(channel(t.page, 16), channel(t.ink, 16), r);
        g = mix(channel(t.page, 8), channel(t.ink, 8), g);
        b = mix(channel(t.page, 0), channel(t.ink, 0), b);
    } else {
        if (pencilTheme()) r = g = b = (r * 30 + g * 59 + b * 11) / 100;     // e-paper has no colour
        r = mix(channel(t.ink, 16), channel(t.page, 16), r);
        g = mix(channel(t.ink, 8), channel(t.page, 8), g);
        b = mix(channel(t.ink, 0), channel(t.page, 0), b);
    }
    return (r << 16) | (g << 8) | b;
}

// the colour of something written or drawn
uint32_t inkColor(uint32_t color) {
    if (!pagesToned()) return color;
    if (!pencilTheme()) return toned(color);
    // coloured pencils keep their colour; black, white and greys are the graphite one, dark enough to read
    const int r = channel(color, 16), g = channel(color, 8), b = channel(color, 0);
    if (std::max({ r, g, b }) - std::min({ r, g, b }) > 40) return color;
    int light = (channel(color, 16) * 30 + channel(color, 8) * 59 + channel(color, 0) * 11) / 100;
    int v = mix(0x1f, 0x86, light);
    return (v << 16) | (v << 8) | v;
}

/* ---------- grain ---------- */
static uint32_t nextRandom(uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }

constexpr int GRAIN = 512;

// how much lighter or darker each dot of the paper is: specks, and for some themes a few fibres
static const int8_t* grain() {
    static std::vector<int8_t> tile;
    static int made = -1;
    int strength = palette().grain;
    if (!strength) return nullptr;
    if (made == settings.theme) return tile.data();
    made = settings.theme;
    tile.assign((size_t)GRAIN * GRAIN, 0);
    uint32_t seed = 0x9e3779b9u + (uint32_t)settings.theme;
    auto random = [&] { return (nextRandom(seed) & 0xffff) / 65535.0f; };
    int sign = palette().dark ? 1 : -1;
    for (auto& v : tile) {
        float r = random();
        v = (int8_t)(sign * (r * r * strength / 2 - strength / 6.0f));
    }
    int fibres = settings.theme == THEME_PAPER ? 900 : settings.theme == THEME_PENCIL ? 120 : 260;
    for (int i = 0; i < fibres; i++) {
        float x = random() * GRAIN, y = random() * GRAIN, a = random() * 6.283f, length = 4 + random() * 14, bend = (random() - 0.5f) * 0.12f;
        int depth = sign * (int)(strength * (0.1f + random() * 0.25f));
        for (float d = 0; d < length; d += 1, a += bend, x += std::cos(a), y += std::sin(a)) {
            int8_t& v = tile[(size_t)(((int)y + GRAIN) % GRAIN) * GRAIN + ((int)x + GRAIN) % GRAIN];
            v = (int8_t)clampTo(v + depth, -127, 127);
        }
    }
    return tile.data();
}

static void addGrain(uint8_t* px, int value) {
    for (int c = 0; c < 3; c++) px[c] = (uint8_t)clampTo(px[c] + value, 0, 255);
}

// Turns a rendered piece of a page into this theme's page. (originX, originY) is where the piece starts on the
// page, so the grain stays with the page. Pictures keep their own colours; on light themes the paper shows through.
void toneImage(Image& img, const std::vector<RECT>& pictures, int originX, int originY, bool textured) {
    if (!pagesToned() || img.empty()) return;
    std::vector<RECT> areas;
    std::vector<Bytes> kept;
    for (const RECT& r : pictures) {
        RECT a{ clampTo<long>(r.left - originX, 0, img.w), clampTo<long>(r.top - originY, 0, img.h),
                clampTo<long>(r.right - originX, 0, img.w), clampTo<long>(r.bottom - originY, 0, img.h) };
        if (a.right <= a.left || a.bottom <= a.top) continue;
        Bytes copy;
        for (long row = a.top; row < a.bottom; row++) {
            auto from = img.px.begin() + ((size_t)row * img.w + a.left) * 4;
            copy.insert(copy.end(), from, from + (size_t)(a.right - a.left) * 4);
        }
        areas.push_back(a);
        kept.push_back(std::move(copy));
    }

    const int8_t* paper = textured ? grain() : nullptr;
    auto speck = [&](int x, int y) { return paper[(size_t)((y + originY) & (GRAIN - 1)) * GRAIN + ((x + originX) & (GRAIN - 1))]; };
    uint32_t last = 0xFFFFFFFF, result = 0;
    uint8_t* px = img.px.data();
    for (int y = 0; y < img.h; y++)
        for (int x = 0; x < img.w; x++, px += 4) {
            uint32_t v = px[0] | (px[1] << 8) | (px[2] << 16);
            if (v != last) { last = v; result = toned(v); }
            px[0] = (uint8_t)result;
            px[1] = (uint8_t)(result >> 8);
            px[2] = (uint8_t)(result >> 16);
            if (paper) addGrain(px, speck(x, y));
        }

    const uint32_t page = palette().page;
    for (size_t i = 0; i < areas.size(); i++) {
        const RECT& a = areas[i];
        const uint8_t* from = kept[i].data();
        for (long y = a.top; y < a.bottom; y++)
            for (long x = a.left; x < a.right; x++, from += 4) {
                uint8_t* to = img.px.data() + ((size_t)y * img.w + x) * 4;
                if (pagesInverted()) { std::copy_n(from, 4, to); continue; }
                for (int c = 0; c < 3; c++) to[c] = (uint8_t)(from[c] * channel(page, c * 8) / 255);
                if (paper) addGrain(to, speck(x, y));
            }
    }
}

// the tooth of the paper, as how much of the graphite stays: a pencil skips the low spots
Image pencilTooth() {
    Image img;
    img.w = img.h = 256;
    img.px.resize((size_t)img.w * img.h * 4);
    uint32_t seed = 11;
    for (size_t i = 0; i < img.px.size(); i += 4) {
        float r = (nextRandom(seed) & 0xffff) / 65535.0f;
        float gone = r > 0.72f ? 235 : r > 0.45f ? 120 : r * 90;
        uint8_t kept = (uint8_t)(255 - gone * 0.62f);
        img.px[i] = img.px[i + 1] = img.px[i + 2] = img.px[i + 3] = kept;
    }
    return img;
}

/* ================= The chooser ================= */
void Window::setLook(int theme) {
    settings.theme = theme;
    saveSettings();
    for (auto w : all) w->themeChanged();
}

// the panel under the "Aa" button: the themes, and whether dark themes darken the pages too
void Window::paintLooks() {
    if (!looksOpen) return;
    const Theme& p = palette();
    hit({ 0, 0, W, H }, [this](Pt) { looksOpen = false; }, L"", IDC_ARROW);
    float height = 14.0f + 22 + 2 * 82 + (p.dark ? 40 : 0) + 4;
    Box panel = box(W - 284, 48, 272, height);
    fill(panel, p.bar, 12);
    stroke(panel, p.border, 12);
    hit(panel, nullptr, L"", IDC_ARROW);

    float x = panel.left + 14, y = panel.top + 12;
    label(L"Theme", box(x, y, 200, 18), p.muted, Align::Left, 12, true);
    y += 24;
    for (int i = 0; i < THEME_COUNT; i++) {
        const Theme& t = themeAt(i);
        Box card = box(x + (i % 2) * 126.0f, y + (i / 2) * 82.0f, 118, 76);
        if (inside(card, mouse)) fill(card, p.hover, 8);
        stroke(card, i == settings.theme ? p.text : p.border, 8, i == settings.theme ? 2.0f : 1.0f);
        Box chip = box(card.left + 6, card.top + 6, 106, 44);
        fill(chip, t.page, 5);
        stroke(chip, p.border, 5);
        label(L"Aa", chip, t.ink, Align::Center, 18, true);
        label(t.name, box(card.left, card.top + 52, 118, 20), p.text, Align::Center, 12);
        hit(card, [this, i](Pt) {
            drag.up = [this, i](Pt) { setLook(i); };
        });
    }
    y += 2 * 82;

    if (p.dark) {
        y += 4;
        Box check = box(x + 2, y + 7, 16, 16);
        fill(check, settings.darkPages ? p.accent : p.field, 3);
        stroke(check, p.border, 3);
        if (settings.darkPages) label(L"✓", check, p.onAccent, Align::Center, 11, true);
        label(L"Darken the pages too", box(x + 26, y, 200, 30), p.text, Align::Left, 13);
        hit(box(x, y, 244, 30), [this](Pt) {
            drag.up = [this](Pt) {
                settings.darkPages = !settings.darkPages;
                setLook(settings.theme);
            };
        });
    }
}
