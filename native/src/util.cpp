#include "util.h"
#include <bcrypt.h>
#include <shlobj.h>
#include <cwctype>

ID2D1Factory* d2dFactory() {
    static ID2D1Factory* f = [] { ID2D1Factory* p = nullptr; D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &p); return p; }();
    return f;
}
IDWriteFactory* writeFactory() {
    static IDWriteFactory* f = [] {
        IDWriteFactory* p = nullptr;
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&p));
        return p;
    }();
    return f;
}
IWICImagingFactory* wicFactory() {
    static IWICImagingFactory* f = [] {
        IWICImagingFactory* p = nullptr;
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&p));
        return p;
    }();
    return f;
}

std::string utf8(const std::wstring& s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string out(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n, nullptr, nullptr);
    return out;
}
std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring out(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}
std::wstring lower(std::wstring s) {
    if (!s.empty()) CharLowerBuffW(s.data(), (DWORD)s.size());
    return s;
}
std::wstring fileName(const std::wstring& path) {
    auto at = path.find_last_of(L"\\/");
    return at == std::wstring::npos ? path : path.substr(at + 1);
}
std::wstring folderOf(const std::wstring& path) {
    auto at = path.find_last_of(L"\\/");
    return at == std::wstring::npos ? L"" : path.substr(0, at);
}
std::wstring fullPath(const std::wstring& path) {
    wchar_t buffer[32768];
    DWORD n = GetFullPathNameW(path.c_str(), 32768, buffer, nullptr);
    return n && n < 32768 ? std::wstring(buffer, n) : path;
}
bool endsWithPdf(const std::wstring& path) {
    return path.size() > 4 && lower(path.substr(path.size() - 4)) == L".pdf";
}
std::wstring formatSize(size_t b) {
    wchar_t s[64];
    if (b < 1024) swprintf_s(s, L"%zu B", b);
    else if (b < 1024 * 1024) swprintf_s(s, L"%.1f KB", b / 1024.0);
    else swprintf_s(s, L"%.1f MB", b / 1048576.0);
    return s;
}
std::wstring uniqueId() {
    static unsigned counter = 0;
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    wchar_t s[64];
    swprintf_s(s, L"%08lx%08lx-%lx-%x", t.dwHighDateTime, t.dwLowDateTime, GetCurrentProcessId(), ++counter);
    return s;
}

bool readFile(const std::wstring& path, Bytes& out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart < (1ll << 31);
    if (ok) {
        out.resize((size_t)size.QuadPart);
        DWORD got = 0;
        ok = out.empty() || (ReadFile(f, out.data(), (DWORD)out.size(), &got, nullptr) && got == out.size());
    }
    CloseHandle(f);
    return ok;
}

bool writeFileSafe(const std::wstring& path, const void* data, size_t size) {
    if (size >= (1ull << 31)) return false;
    std::wstring temp = path + L"." + uniqueId() + L".tmp";
    HANDLE f = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    bool ok = (!size || (WriteFile(f, data, (DWORD)size, &put, nullptr) && put == size)) && FlushFileBuffers(f);
    CloseHandle(f);
    if (ok) {
        if (fileExists(path)) ok = ReplaceFileW(path.c_str(), temp.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr) != 0;
        else ok = MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH) != 0;
    }
    if (!ok) {
        DWORD error = GetLastError();
        DeleteFileW(temp.c_str());
        SetLastError(error);
    }
    return ok;
}

bool fileExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::vector<std::wstring> listFiles(const std::wstring& folder, const std::wstring& pattern) {
    std::vector<std::wstring> out;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((folder + L"\\" + pattern).c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return out;
    do if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) out.push_back(folder + L"\\" + d.cFileName);
    while (FindNextFileW(h, &d));
    FindClose(h);
    std::sort(out.begin(), out.end());
    return out;
}

std::wstring takeOverFolder(const std::wstring& before, const std::wstring& now) {
    // not fileExists: that one says no to folders
    auto there = [](const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; };
    if (!there(now) && there(before) && !MoveFileW(before.c_str(), now.c_str())) return before;
    return now;
}

std::wstring dataDir(const std::wstring& sub) {
    static std::wstring root = [] {
        wchar_t env[1024];
        DWORD n = GetEnvironmentVariableW(L"" APP_DATA_VAR, env, 1024);
        if (n && n < 1024) return std::wstring(env, n);
        PWSTR base = nullptr;
        std::wstring r = L".";
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) r = base;
        CoTaskMemFree(base);
        std::wstring now = r + L"\\" APP_ID, before = r + L"\\" OLD_APP_ID;
        return takeOverFolder(before, now);
    }();
    CreateDirectoryW(root.c_str(), nullptr);
    if (sub.empty()) return root;
    std::wstring path = root + L"\\" + sub;
    CreateDirectoryW(path.c_str(), nullptr);
    return path;
}

std::string sha256Hex(const Bytes& data) {
    unsigned char digest[32]{};
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<PUCHAR>(data.data()), (ULONG)data.size(), digest, 32) != 0) return {};
    static const char* hex = "0123456789abcdef";
    std::string s;
    for (unsigned char b : digest) { s += hex[b >> 4]; s += hex[b & 15]; }
    return s;
}

bool isJpeg(const Bytes& f) { return f.size() > 3 && f[0] == 0xFF && f[1] == 0xD8 && f[2] == 0xFF; }

bool decodeImage(const Bytes& file, Image& out, int maxSide) {
    if (file.empty()) return false;
    Com<IWICStream> stream;
    Com<IWICBitmapDecoder> decoder;
    Com<IWICBitmapFrameDecode> frame;
    Com<IWICBitmapScaler> scaler;
    Com<IWICFormatConverter> converter;
    auto wic = wicFactory();
    if (!wic || FAILED(wic->CreateStream(&stream))
        || FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(file.data()), (DWORD)file.size()))
        || FAILED(wic->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder))
        || FAILED(decoder->GetFrame(0, &frame))) return false;
    UINT w = 0, h = 0;
    frame->GetSize(&w, &h);
    if (!w || !h || w > 30000 || h > 30000) return false;
    double k = std::min(1.0, (double)maxSide / std::max(w, h));
    UINT tw = std::max(1u, (UINT)(w * k + 0.5)), th = std::max(1u, (UINT)(h * k + 0.5));
    IWICBitmapSource* source = frame;
    if (k < 1) {
        if (FAILED(wic->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(frame, tw, th, WICBitmapInterpolationModeFant))) return false;
        source = scaler;
    }
    if (FAILED(wic->CreateFormatConverter(&converter))
        || FAILED(converter->Initialize(source, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
    source = converter;
    // phone photos record how the camera was held instead of turning the pixels
    Com<IWICMetadataQueryReader> metadata;
    Com<IWICBitmap> held;
    Com<IWICBitmapFlipRotator> turned;
    if (isJpeg(file) && SUCCEEDED(frame->GetMetadataQueryReader(&metadata))) {
        PROPVARIANT v;
        PropVariantInit(&v);
        int orientation = SUCCEEDED(metadata->GetMetadataByName(L"/app1/ifd/{ushort=274}", &v)) && v.vt == VT_UI2 ? v.uiVal : 1;
        PropVariantClear(&v);
        static const int how[] = { 0, 0, WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate180, WICBitmapTransformFlipVertical,
            WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate90,
            WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate270 };
        if (orientation > 1 && orientation <= 8) {
            if (FAILED(wic->CreateBitmapFromSource(source, WICBitmapCacheOnLoad, &held))
                || FAILED(wic->CreateBitmapFlipRotator(&turned))
                || FAILED(turned->Initialize(held, (WICBitmapTransformOptions)how[orientation]))) return false;
            source = turned;
            if (FAILED(source->GetSize(&tw, &th))) return false;
        }
    }
    out.w = tw;
    out.h = th;
    out.px.resize((size_t)tw * th * 4);
    return SUCCEEDED(source->CopyPixels(nullptr, tw * 4, (UINT)out.px.size(), out.px.data()));
}

bool encodeImage(const Image& img, bool jpeg, Bytes& out) {
    if (img.empty()) return false;
    auto wic = wicFactory();
    Com<IStream> stream;
    Com<IWICBitmapEncoder> encoder;
    Com<IWICBitmapFrameEncode> frame;
    Com<IPropertyBag2> options;
    Com<IWICBitmap> bitmap;
    Com<IWICFormatConverter> converter;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))
        || FAILED(wic->CreateEncoder(jpeg ? GUID_ContainerFormatJpeg : GUID_ContainerFormatPng, nullptr, &encoder))
        || FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache))
        || FAILED(encoder->CreateNewFrame(&frame, &options))) return false;
    if (jpeg) {
        PROPBAG2 name{};
        name.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT v;
        VariantInit(&v);
        v.vt = VT_R4;
        v.fltVal = 0.92f;
        options->Write(1, &name, &v);
    }
    if (FAILED(frame->Initialize(options)) || FAILED(frame->SetSize(img.w, img.h))) return false;
    WICPixelFormatGUID format = jpeg ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA;
    if (FAILED(frame->SetPixelFormat(&format))
        || FAILED(wic->CreateBitmapFromMemory(img.w, img.h, GUID_WICPixelFormat32bppBGRA, img.w * 4, (UINT)img.px.size(),
                                              const_cast<BYTE*>(img.px.data()), &bitmap))
        || FAILED(wic->CreateFormatConverter(&converter))
        || FAILED(converter->Initialize(bitmap, format, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))
        || FAILED(frame->WriteSource(converter, nullptr))
        || FAILED(frame->Commit()) || FAILED(encoder->Commit())) return false;
    STATSTG stat{};
    HGLOBAL memory = nullptr;
    if (FAILED(stream->Stat(&stat, STATFLAG_NONAME)) || FAILED(GetHGlobalFromStream(stream, &memory))) return false;
    auto p = static_cast<const uint8_t*>(GlobalLock(memory));
    out.assign(p, p + (size_t)stat.cbSize.QuadPart);
    GlobalUnlock(memory);
    return true;
}

ID2D1Bitmap* uploadBitmap(ID2D1RenderTarget* target, const Image& img) {
    if (img.empty()) return nullptr;
    Bytes px = img.px;
    for (size_t i = 0; i < px.size(); i += 4) {
        int a = px[i + 3];
        if (a < 255) for (int c = 0; c < 3; c++) px[i + c] = (uint8_t)(px[i + c] * a / 255);
    }
    ID2D1Bitmap* bitmap = nullptr;
    target->CreateBitmap(D2D1::SizeU(img.w, img.h), px.data(), img.w * 4,
        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &bitmap);
    return bitmap;
}
