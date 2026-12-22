// The typewriter: what has been typed, how it is shown, and the keys and bars in motion.
// typewriter.cpp: text and state   typewriter_scene.cpp: the picture   typewriter_light.cpp: the lamp
// typewriter_sound.cpp: the recordings   typing.cpp: its place in the window
#pragma once
#include "typewriter_layout.h"
#include "util.h"
#include <map>
#include <memory>

namespace tw {

constexpr float SHEET_W = 680, TEXT_W = 560, LINE_H = 38, TOP = 900;    // the sheet in its own units
constexpr double RISE = 55, HOLD = 25, FALL = 110;                      // a typebar's swing, ms

double now();                                   // ms
float swing(double age);                        // 0 resting in the fan, 1 against the paper
std::wstring assetFolder();                     // the pictures and sounds beside the exe

struct Line {
    std::wstring text;
    size_t start;                               // of its first character in everything typed
};

class Sound {
public:
    Sound();
    ~Sound();
    void key();
    void space();
    void back();
    void carriageReturn();
    void bell();
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// white keeps a colour, warm tints it, dark is shadow: multiplied over the whole picture
Image lightMap(int w, int h, float screenW, float screenH, float printX, float printY, float reach, bool ambient);

}

class Typewriter {
public:
    static Typewriter& shared();                // one sheet, however many windows

    bool ambient = false, zoomed = false, muted = false, literata = false;
    bool active = false;                        // open when the app was last used
    bool empty() const { return text.empty(); }
    void save() const;
    void clear();
    void type(wchar_t c);                       // a character, '\r' or backspace
    void press(wchar_t key);                    // a key of the machine goes down
    void letGo();
    std::vector<tw::Line> lines();
    IDWriteTextFormat* format() const;

    // draws into the target; true while something is still moving
    bool paint(ID2D1RenderTarget* target, float width, float height);
    void drop();                                // the pictures, which belong to the target

private:
    Typewriter();
    ~Typewriter() = default;
    std::wstring text;
    std::map<std::wstring, std::vector<std::wstring>> wrapped;     // by paragraph, so only the last is redone
    std::map<wchar_t, double> struck;           // when each bar was set going
    std::map<wchar_t, double> pressed;          // keys held, since when
    std::map<wchar_t, double> lifted;           // keys let go, to be seen a moment longer
    double ribbonAt = -1e9, typedAt = -1e9;
    bool rang = false;
    std::unique_ptr<tw::Sound> sound;
    struct Scene;
    std::shared_ptr<Scene> scene;

    float widthOf(const std::wstring& s) const;
    std::vector<std::wstring> wrap(const std::wstring& paragraph) const;
    tw::Sound* audible();
};
