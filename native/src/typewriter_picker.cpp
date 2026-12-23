// Choosing a typewriter: a picture of each, and "Get" under the one that has to be downloaded first.
#include "app.h"
#include "typewriter.h"
#include "typewriter_addon.h"
#include "typewriter_download.h"

namespace {

struct Choice {
    bool classic;
    int picture;
    const wchar_t *name, *hint;
};
constexpr Choice CHOICES[] = {
    { false, PREVIEW_MINIMAL, L"Minimal", L"A sheet, a lamp and a strike post" },
    { true, PREVIEW_CLASSIC, L"Classic", L"Keys, typebars and ribbon" },
};
constexpr float SHOT_W = 300, SHOT_H = 188, GAP_ = 16;       // the pictures are 16:10

const wchar_t* why(tw::Fetch failed) {
    if (failed == tw::Fetch::Offline) return L"Could not download. Check your connection.";
    if (failed == tw::Fetch::Damaged) return L"The download did not arrive intact.";
    return L"Could not save it on this computer.";
}

}

void Window::chooseTypewriter() {
    typewriterPicker = true;
    invalidate();
}

void Window::takeTypewriter(bool classic) {
    Typewriter& t = Typewriter::shared();
    t.classic = classic;
    t.drop();
    t.save();
    typewriterPicker = false;
    startTyping();
    for (Window* w : all) w->invalidate();
}

void Window::dropTypewriterShots() {
    for (auto& shot : typewriterShots) release(shot);
}

void Window::paintTypewriterPicker() {
    if (!typewriterPicker) return;
    const Theme& p = palette();
    fill({ 0, 0, W, H }, 0x000000, 0, .5f);
    hit({ 0, 0, W, H }, [this](Pt) { typewriterPicker = false; }, L"", IDC_ARROW);

    const float count = (float)std::size(CHOICES);
    const float shotW = std::min(SHOT_W, (W - 40 - GAP_ * (count + 1)) / count), shotH = shotW * SHOT_H / SHOT_W;
    const float width = count * shotW + (count + 1) * GAP_, height = shotH + 164;
    Box panel = box((W - width) / 2, std::max(8.0f, (H - height) / 2), width, height);
    fill(panel, p.bar, 12);
    stroke(panel, p.border, 12);
    hit(panel, nullptr, L"", IDC_ARROW);
    label(L"Choose a typewriter", box(panel.left + GAP_, panel.top + 10, width - 2 * GAP_, 24), p.text, Align::Left, 15, true);

    for (size_t i = 0; i < std::size(CHOICES); i++) {
        const Choice& c = CHOICES[i];
        const bool here = !c.classic || tw::classicInstalled();
        const Box shot = box(panel.left + GAP_ + i * (shotW + GAP_), panel.top + 44, shotW, shotH);
        if (!typewriterShots[i]) {
            HRSRC found = FindResourceW(nullptr, MAKEINTRESOURCEW(c.picture), RT_RCDATA);
            const auto* data = found ? (const uint8_t*)LockResource(LoadResource(nullptr, found)) : nullptr;
            Image img;
            if (data && decodeImage(Bytes(data, data + SizeofResource(nullptr, found)), img, (int)(SHOT_W * scale)))
                typewriterShots[i] = upload(img);
        }
        if (typewriterShots[i]) rt->DrawBitmap(typewriterShots[i], shot);
        stroke(shot, here && inside(shot, mouse) ? p.text : p.border, 0, here && inside(shot, mouse) ? 2.0f : 1.0f);
        label(c.name, box(shot.left, shot.bottom + 8, shotW, 20), p.text, Align::Left, 14, true);
        label(c.hint, box(shot.left, shot.bottom + 28, shotW, 18), p.muted, Align::Left, 12);

        const Box under = box(shot.left, shot.bottom + 54, shotW, 32);
        const tw::Fetch state = tw::fetchState();
        if (here) {
            onClick(shot, [this, classic = c.classic] { takeTypewriter(classic); });
            button(under, L"Use", PRIMARY, [this, classic = c.classic] { takeTypewriter(classic); });
        } else if (state == tw::Fetch::Running) {
            fill(under, p.field, 7);
            fill(box(under.left, under.top, shotW * tw::fetchPercent() / 100, 32), p.on, 7, .45f);
            label(L"Downloading… " + std::to_wstring(tw::fetchPercent()) + L"%", under, p.text);
        } else {
            wchar_t text[64];
            swprintf_s(text, L"%s · %.1f MB", state == tw::Fetch::Idle ? L"Get" : L"Try again", tw::ADDON_SIZE / 1e6);
            button(under, text, 0, [this] { tw::fetchClassic(hwnd, WM_APP_FETCH); invalidate(); }, L"Downloads it from the app's page on GitHub");
            if (state != tw::Fetch::Idle)
                label(why(state), box(shot.left, under.bottom + 2, shotW, 16), p.dark ? 0xf87171 : 0xb91c1c, Align::Left, 11);
        }
    }
}
