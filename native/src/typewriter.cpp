// What has been typed and what a key does. It is kept in the data folder as it is written.
#include "typewriter.h"
#include "typewriter_download.h"
#include "app.h"
#include <cwctype>

namespace tw {

double now() {
    static const double perMs = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f.QuadPart / 1000.0; }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart / perMs;
}

float swing(double age) {
    if (age < 0) return 0;
    if (age < RISE) return (float)((age / RISE) * (age / RISE));
    if (age < RISE + HOLD) return 1;
    double left = std::max(0.0, 1 - (age - RISE - HOLD) / FALL);
    return (float)std::pow(left, 1.5);
}

std::wstring assetFolder() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return folderOf(path) + L"\\typewriter\\";
}

}

using namespace tw;

constexpr int PAGE_CHARS = 65;          // the minimal one's line, as long as an ordinary page's

static std::wstring keptFile() { return dataDir() + L"\\typewriter.txt"; }

// the file: a line of switches and the beam's numbers, then the text
Typewriter::Typewriter() {
    Bytes data;
    if (!readFile(keptFile(), data)) return;
    std::string all(data.begin(), data.end());
    size_t end = all.find('\n');
    if (end == std::string::npos) return;
    bool* switches[] = { &ambient, &zoomed, &muted, &literata, &active, &classic };
    for (size_t i = 0; i < std::size(switches) && i < end; i++) *switches[i] = all[i] == '1';
    const size_t numbers = all.find(' ');
    if (numbers < end) sscanf_s(all.c_str() + numbers, "%f %f %f", &glow, &cone, &soft);
    text = wide(all.substr(end + 1));
}

Typewriter& Typewriter::shared() {
    static Typewriter* one = new Typewriter();     // never freed: COM is gone by the time statics are
    return *one;
}

void Typewriter::save() const {
    std::string all;
    for (bool on : { ambient, zoomed, muted, literata, active, classic }) all += on ? '1' : '0';
    all += ' ' + std::to_string(glow) + ' ' + std::to_string(cone) + ' ' + std::to_string(soft) + '\n' + utf8(text);
    writeFileSafe(keptFile(), all.data(), all.size());
}

void Typewriter::clear() {
    text.clear();
    rang = false;
}

bool Typewriter::showsClassic() const { return classic && classicInstalled(); }

// the classic's is what fits on the sheet in the picture
float Typewriter::lineWidth() const { return showsClassic() ? TEXT_W : widthOf(std::wstring(PAGE_CHARS, L'0')); }

IDWriteTextFormat* Typewriter::format() const {
    static IDWriteTextFormat* formats[3]{};
    const int kind = literata ? 0 : showsClassic() ? 1 : 2;
    IDWriteTextFormat*& f = formats[kind];
    if (!f) {
        const wchar_t* names[] = { UI_FONT, L"Courier Prime", L"Special Elite" };
        writeFactory()->CreateTextFormat(names[kind], uiCollection(), DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, kind == 0 ? 22.0f : 21.0f, L"", &f);
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    return f;
}

bool Typewriter::paint(ID2D1RenderTarget* target, float width, float height) {
    return showsClassic() ? paintClassic(target, width, height) : paintMinimal(target, width, height);
}

float Typewriter::widthOf(const std::wstring& s) const {
    Com<IDWriteTextLayout> layout;
    if (FAILED(writeFactory()->CreateTextLayout(s.c_str(), (UINT32)s.size(), format(), 100000, LINE_H, &layout))) return 0;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    return m.widthIncludingTrailingWhitespace;
}

std::vector<std::wstring> Typewriter::wrap(const std::wstring& paragraph, float width) const {
    std::vector<std::wstring> out;
    std::wstring line;
    for (size_t at = 0; at < paragraph.size();) {
        size_t end = at;                                       // a word and the spaces after it
        while (end < paragraph.size() && !iswspace(paragraph[end])) end++;
        size_t wordEnd = end;
        while (end < paragraph.size() && iswspace(paragraph[end])) end++;
        if (!line.empty() && widthOf(line + paragraph.substr(at, wordEnd - at)) > width) {
            out.push_back(line);
            line.clear();
        }
        line += paragraph.substr(at, end - at);
        at = end;
        while (line.size() > 1 && !iswspace(line.back()) && widthOf(line) > width) {    // a word longer than a line
            size_t n = line.size() - 1;
            while (n > 1 && widthOf(line.substr(0, n)) > width) n--;
            out.push_back(line.substr(0, n));
            line.erase(0, n);
        }
    }
    out.push_back(line);
    return out;
}

std::vector<Line> Typewriter::lines() {
    const float width = lineWidth();
    std::vector<Line> out;
    for (size_t from = 0;;) {
        size_t to = text.find(L'\n', from);
        std::wstring paragraph = text.substr(from, to == std::wstring::npos ? std::wstring::npos : to - from);
        std::wstring keyName = std::to_wstring((int)width) + (literata ? L"L" : showsClassic() ? L"C" : L"S") + paragraph;
        auto found = wrapped.find(keyName);
        if (found == wrapped.end()) {
            if (wrapped.size() > 4000) wrapped.clear();
            found = wrapped.emplace(keyName, wrap(paragraph, width)).first;
        }
        size_t start = from;
        for (const std::wstring& line : found->second) {
            out.push_back({ line, start });
            start += line.size();
        }
        if (to == std::wstring::npos) return out;
        from = to + 1;
    }
}

Sound* Typewriter::audible() {
    if (muted) return nullptr;
    if (!sound) sound = std::make_unique<Sound>();
    return sound.get();
}

// the key under a character: a shifted sign is typed by the key of the plain one
static wchar_t keyFor(wchar_t c) {
    static const std::wstring shifted = L"!@#$%^&*()_:\"<>?", plain = L"1234567890-;',./";
    size_t at = shifted.find(c);
    return at != std::wstring::npos ? plain[at] : (wchar_t)towupper(c);
}

void Typewriter::type(wchar_t c) {
    if (c == 8) {
        if (text.empty()) return;
        text.pop_back();
        if (auto* s = audible()) s->back();
    } else if (c == L'\r') {
        text += L'\n';
        if (auto* s = audible()) s->carriageReturn();
    } else {
        text += c;
        press(keyFor(c));
        if (c == L' ') { if (auto* s = audible()) s->space(); }
        else {
            struck[keyFor(c)] = typedAt = ribbonAt = now();
            if (auto* s = audible()) s->key();
        }
    }
    // the bell warns, as the margin bell does, once a line is nearly full
    bool full = widthOf(lines().back().text) > lineWidth() * .85f;
    if (full && !rang) if (auto* s = audible()) s->bell();
    rang = full;
}

void Typewriter::press(wchar_t key) { pressed[key] = now(); }

void Typewriter::letGo() {
    for (auto& [key, since] : pressed) lifted[key] = since;
    pressed.clear();
}
