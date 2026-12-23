// Downloads the pack made by tools/typewriter/make_addon.py, checks it against the fingerprint built
// into the app, and unpacks it into the data folder. Nothing is kept unless all of it arrived intact.
#include "typewriter_download.h"
#include "typewriter_addon.h"
#include <winhttp.h>
#include <atomic>
#include <thread>

namespace tw {

namespace {

std::atomic<Fetch> state{ Fetch::Idle };
std::atomic<int> percent{ 0 };

std::wstring folder() { return dataDir() + L"\\" + ADDON_FOLDER; }

struct Internet {
    HINTERNET h;
    Internet(HINTERNET h) : h(h) {}
    ~Internet() { if (h) WinHttpCloseHandle(h); }
    operator HINTERNET() const { return h; }
};

// the address built in, or the one in %APP_ADDON_VAR% to try a pack before it is published
std::wstring address() {
    wchar_t env[1024];
    DWORD n = GetEnvironmentVariableW(L"" APP_ADDON_VAR, env, 1024);
    return n && n < 1024 ? std::wstring(env, n) : ADDON_URL;
}

bool download(Bytes& out, HWND notify, UINT message) {
    const std::wstring url = address();
    URL_COMPONENTS parts{ sizeof parts };
    wchar_t host[256]{}, path[1024]{};
    parts.lpszHostName = host;
    parts.dwHostNameLength = 256;
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) return false;
    Internet session = WinHttpOpen(L"" APP_ID, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!session) return false;
    Internet server = WinHttpConnect(session, host, parts.nPort, 0);
    if (!server) return false;
    Internet request = WinHttpOpenRequest(server, L"GET", path, nullptr, nullptr, nullptr,
                                          parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    DWORD status = 0, size = sizeof status;
    if (!request || !WinHttpSendRequest(request, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(request, nullptr)
        || !WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr)
        || status != 200) return false;
    out.reserve(ADDON_SIZE);
    for (;;) {
        DWORD ready = 0, got = 0;
        if (!WinHttpQueryDataAvailable(request, &ready)) return false;
        if (!ready) return true;
        const size_t at = out.size();
        if (at + ready > ADDON_SIZE) return true;       // too long to be the pack: the check will say so
        out.resize(at + ready);
        if (!WinHttpReadData(request, &out[at], ready, &got)) return false;
        out.resize(at + got);
        const int done = (int)(out.size() * 100 / ADDON_SIZE);
        if (done != percent.exchange(done)) PostMessageW(notify, message, 0, 0);
    }
}

// written beside the folder and moved into place, so half a typewriter is never there
bool unpack(const Bytes& pack) {
    const std::wstring part = std::wstring(ADDON_FOLDER) + L".part";
    const std::wstring root = dataDir(part) + L"\\";
    Reader in(pack);
    char magic[4]{};
    if (!in.raw(magic, 4) || memcmp(magic, "TWPK", 4)) return false;
    for (uint32_t i = 0, n = in.value<uint32_t>(); i < n; i++) {
        const std::wstring name = in.str();
        const Bytes data = in.blob();
        if (!in.ok || name.empty() || name.find(L"..") != std::wstring::npos || name.find(L':') != std::wstring::npos) return false;
        for (size_t slash = name.find(L'\\'); slash != std::wstring::npos; slash = name.find(L'\\', slash + 1))
            CreateDirectoryW((root + name.substr(0, slash)).c_str(), nullptr);
        if (!writeFileSafe(root + name, data.data(), data.size())) return false;
    }
    return MoveFileW((dataDir() + L"\\" + part).c_str(), folder().c_str()) != 0 || classicInstalled();
}

}

bool classicInstalled() {
    const DWORD a = GetFileAttributesW(folder().c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring classicFolder() { return folder() + L"\\"; }

void fetchClassic(HWND notify, UINT message) {
    if (state.exchange(Fetch::Running) == Fetch::Running) return;
    percent = 0;
    std::thread([notify, message] {
        Bytes pack;
        if (!download(pack, notify, message)) state = Fetch::Offline;
        else if (pack.size() != ADDON_SIZE || sha256Hex(pack) != ADDON_SHA256) state = Fetch::Damaged;
        else state = unpack(pack) ? Fetch::Idle : Fetch::NotSaved;
        PostMessageW(notify, message, 0, 0);
    }).detach();
}

Fetch fetchState() { return state; }
int fetchPercent() { return percent; }

}
