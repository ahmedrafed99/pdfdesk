// Small helpers: strings, files, app data folder, hashing, images (WIC) and the shared COM factories.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include "name.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

using Bytes = std::vector<uint8_t>;

template <class T> void release(T*& p) { if (p) { p->Release(); p = nullptr; } }

template <class T> struct Com {
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { release(p); }
    T** operator&() { release(p); return &p; }
    T* operator->() const { return p; }
    operator T*() const { return p; }
};

ID2D1Factory* d2dFactory();
IDWriteFactory* writeFactory();
IWICImagingFactory* wicFactory();

std::string utf8(const std::wstring& s);
std::wstring wide(const std::string& s);
std::wstring lower(std::wstring s);
std::wstring fileName(const std::wstring& path);
std::wstring folderOf(const std::wstring& path);
std::wstring fullPath(const std::wstring& path);
bool endsWithPdf(const std::wstring& path);
std::wstring formatSize(size_t bytes);
std::wstring uniqueId();

bool readFile(const std::wstring& path, Bytes& out);
// writes beside the target and swaps it in, so a failed write never damages an existing file
bool writeFileSafe(const std::wstring& path, const void* data, size_t size);
bool fileExists(const std::wstring& path);
std::vector<std::wstring> listFiles(const std::wstring& folder, const std::wstring& pattern);

// the folder of settings and signatures: %LOCALAPPDATA%\APP_ID, or %APP_DATA_VAR% when set (see name.h)
std::wstring dataDir(const std::wstring& sub = L"");
// moves the folder of an old name to the new one and returns the one to use: still the old one if it cannot be moved
std::wstring takeOverFolder(const std::wstring& before, const std::wstring& now);
std::string sha256Hex(const Bytes& data);

// 32-bit BGRA, straight (not premultiplied) alpha
struct Image {
    int w = 0, h = 0;
    Bytes px;
    bool empty() const { return w <= 0 || h <= 0; }
};
bool decodeImage(const Bytes& file, Image& out, int maxSide = 2400);
bool encodeImage(const Image& img, bool jpeg, Bytes& out);
bool isJpeg(const Bytes& file);
ID2D1Bitmap* uploadBitmap(ID2D1RenderTarget* target, const Image& img);   // premultiplies the alpha

class Writer {
public:
    Bytes data;
    void raw(const void* p, size_t n) { auto b = static_cast<const uint8_t*>(p); data.insert(data.end(), b, b + n); }
    template <class T> void value(const T& v) { raw(&v, sizeof v); }
    void str(const std::wstring& s) { value(static_cast<uint32_t>(s.size())); raw(s.data(), s.size() * sizeof(wchar_t)); }
    void blob(const Bytes& b) { value(static_cast<uint64_t>(b.size())); raw(b.data(), b.size()); }
};

class Reader {
    const Bytes& data;
    size_t at = 0;
public:
    bool ok = true;
    explicit Reader(const Bytes& d) : data(d) {}
    bool raw(void* p, size_t n) {
        if (!ok || n > data.size() - at) return ok = false;
        if (n) memcpy(p, data.data() + at, n);
        at += n;
        return true;
    }
    template <class T> T value() { T v{}; raw(&v, sizeof v); return v; }
    // element count that cannot exceed what is left, so a damaged file cannot ask for huge buffers
    size_t count(size_t each) {
        auto n = value<uint32_t>();
        if (!ok || n > (data.size() - at) / each) { ok = false; return 0; }
        return n;
    }
    std::wstring str() { std::wstring s(count(sizeof(wchar_t)), 0); raw(s.data(), s.size() * sizeof(wchar_t)); return s; }
    Bytes blob() {
        auto n = value<uint64_t>();
        if (!ok || n > data.size() - at) { ok = false; return {}; }
        Bytes b(static_cast<size_t>(n));
        raw(b.data(), b.size());
        return b;
    }
};
