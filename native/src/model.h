// The things added on top of a PDF (text, drawings, images), in view points: the page as shown, y down.
#pragma once
#include "util.h"
#include <map>
#include <memory>

constexpr float LINE = 1.2f;

enum class Kind : int32_t { Text, Draw, Image };

struct Font {
    const wchar_t* label;
    const wchar_t* screen;      // matches the metrics of the PDF standard font
    float baseline;             // first baseline, in em
    const char* regular;
    const char* bold;
};
const Font& fontOf(int index);
constexpr int FONT_COUNT = 3;

struct Pt {
    float x = 0, y = 0;
    bool operator==(const Pt&) const = default;
};

struct Obj {
    int32_t id = 0;
    Kind kind = Kind::Text;
    int32_t page = 0;
    float x = 0, y = 0, w = 0, h = 0;
    // text
    std::wstring text;
    int32_t font = 0;
    float size = 16;
    bool bold = false;
    // text and drawings
    uint32_t color = 0x111111;
    // drawings: points are relative to a box of bw x bh, stretched to w x h
    float width = 2, bw = 0, bh = 0;
    bool highlight = false;
    std::vector<Pt> points;
    // images
    int32_t asset = 0;
    bool operator==(const Obj&) const = default;
};

struct Asset {
    Bytes file;                 // PNG or JPEG
    int32_t w = 0, h = 0;
};
using Assets = std::map<int32_t, Asset>;

// one smoothed stroke as cubic segments, shared by the screen and the saved file
struct Curve { Pt c1, c2, end; };
void smoothPath(const std::vector<Pt>& pts, Pt& start, std::vector<Curve>& out);
std::vector<Pt> placedPoints(const Obj& o);
float drawnWidth(const Obj& o);             // of a drawing's line, which grows when the drawing is resized

// text laid out with fixed baselines so that the screen and the saved file agree
IDWriteTextLayout* textLayout(const std::wstring& text, int font, float size, bool bold);
void textBox(const Obj& o, float& w, float& h);
bool renderText(const Obj& o, float scale, Image& out);

void writeObjects(Writer& out, const std::vector<Obj>& objects);
std::vector<Obj> readObjects(Reader& in);
