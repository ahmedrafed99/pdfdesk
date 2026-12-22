// The files opened lately, newest first: where each one was left, and where its cover picture is kept.
#include "app.h"

constexpr size_t MAX_RECENT = 12;

static std::wstring listFile() { return dataDir() + L"\\recent.txt"; }

std::wstring coverFile(const std::wstring& path) {
    std::string key = utf8(lower(path));
    return dataDir(L"covers") + L"\\" + wide(sha256Hex(Bytes(key.begin(), key.end()))) + L".png";
}

// one line per file: page, number of pages, path
static std::vector<Recent>& list() {
    static std::vector<Recent> files = [] {
        std::vector<Recent> out;
        Bytes data;
        if (!readFile(listFile(), data)) return out;
        std::wstring all = wide(std::string(data.begin(), data.end()));
        for (size_t from = 0; from < all.size() && out.size() < MAX_RECENT;) {
            size_t to = all.find(L'\n', from);
            if (to == std::wstring::npos) to = all.size();
            std::wstring line = all.substr(from, to - from);
            from = to + 1;
            size_t first = line.find(L'\t'), second = line.find(L'\t', first + 1);
            if (first == std::wstring::npos || second == std::wstring::npos) continue;
            out.push_back({ line.substr(second + 1), _wtoi(line.c_str()), _wtoi(line.c_str() + first + 1) });
        }
        return out;
    }();
    return files;
}

static void store() {
    std::wstring all;
    for (auto& f : list()) all += std::to_wstring(f.page) + L"\t" + std::to_wstring(f.count) + L"\t" + f.path + L"\n";
    std::string bytes = utf8(all);
    writeFileSafe(listFile(), bytes.data(), bytes.size());
}

static auto find(const std::wstring& path) {
    return std::find_if(list().begin(), list().end(), [key = lower(path)](const Recent& f) { return lower(f.path) == key; });
}

const std::vector<Recent>& recentFiles() { return list(); }

void addRecent(const std::wstring& path, int page, int count) {
    if (auto it = find(path); it != list().end()) list().erase(it);
    list().insert(list().begin(), { path, page, count });
    while (list().size() > MAX_RECENT) {
        DeleteFileW(coverFile(list().back().path).c_str());
        list().pop_back();
    }
    store();
}

void updateRecent(const std::wstring& path, int page) {
    auto it = find(path);
    if (it == list().end() || it->page == page) return;
    it->page = page;
    store();
}

void forgetRecent(const std::wstring& path) {
    auto it = find(path);
    if (it == list().end()) return;
    DeleteFileW(coverFile(it->path).c_str());
    list().erase(it);
    store();
}
