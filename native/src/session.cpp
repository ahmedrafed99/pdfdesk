// Autosave: while a document has unsaved edits, they and a copy of the file are kept on disk.
// A window that closes normally removes them, so anything found at start was lost in a crash or shutdown.
#include "app.h"

constexpr uint32_t MAGIC = 0x31535450;     // "PTS1"

static std::wstring sessionDir() { return dataDir(L"sessions"); }

void Window::autosave() {
    KillTimer(hwnd, TIMER_AUTOSAVE);
    if (!doc) return;
    if (!dirty()) return dropSession();
    std::wstring base = sessionDir() + L"\\" + sessionId;
    if (!sessionHasCopy) {
        const Bytes& b = doc->bytes();
        if (!writeFileSafe(base + L".pdf", b.data(), b.size())) return toast(L"Could not autosave your changes", true);
        sessionHasCopy = true;
    }
    Writer w;
    w.value(MAGIC);
    w.str(docPath);
    w.str(docName);
    w.value(neverSaved);
    writeObjects(w, objects);
    writeObjects(w, saved);
    std::set<int> used;
    for (auto& o : objects) if (o.kind == Kind::Image) used.insert(o.asset);
    for (auto& o : saved) if (o.kind == Kind::Image) used.insert(o.asset);
    w.value((uint32_t)used.size());
    for (int id : used) {
        const Asset& a = assets[id];
        w.value(id); w.value(a.w); w.value(a.h); w.blob(a.file);
    }
    w.value(nextId);
    w.value(zoom); w.value(fit); w.value(scrollX); w.value(scrollY);
    w.str(markKey);
    if (!writeFileSafe(base + L".edits", w.data.data(), w.data.size())) toast(L"Could not autosave your changes", true);
}

void Window::dropSession() {
    KillTimer(hwnd, TIMER_AUTOSAVE);
    std::wstring base = sessionDir() + L"\\" + sessionId;
    DeleteFileW((base + L".edits").c_str());
    DeleteFileW((base + L".pdf").c_str());
    sessionHasCopy = false;
}

void Window::restoreSession(const std::wstring& file) {
    Bytes data;
    auto copy = std::make_shared<Bytes>();
    std::wstring base = file.substr(0, file.size() - 6);       // without ".edits"
    if (!readFile(file, data) || !readFile(base + L".pdf", *copy)) return toast(L"Unsaved edits were found but could not be read", true);
    struct State {
        std::wstring path, name, markKey;
        bool neverSaved, fit;
        std::vector<Obj> objects, saved;
        Assets assets;
        int nextId;
        float zoom, x, y;
    };
    auto s = std::make_shared<State>();
    Reader r(data);
    if (r.value<uint32_t>() != MAGIC) return;
    s->path = r.str();
    s->name = r.str();
    s->neverSaved = r.value<bool>();
    s->objects = readObjects(r);
    s->saved = readObjects(r);
    for (size_t i = 0, n = r.count(20); i < n && r.ok; i++) {
        int id = r.value<int32_t>();
        Asset a;
        a.w = r.value<int32_t>();
        a.h = r.value<int32_t>();
        a.file = r.blob();
        s->assets[id] = std::move(a);
    }
    s->nextId = r.value<int>();
    s->zoom = r.value<float>(); s->fit = r.value<bool>(); s->x = r.value<float>(); s->y = r.value<float>();
    if (!r.ok) return toast(L"Unsaved edits were found but are damaged", true);
    s->markKey = r.str();              // absent from older autosaves
    std::wstring id = fileName(base);
    loading = true;
    loadWithPassword(copy, s->name, "", [this, s, id](std::unique_ptr<Document> d) {
        loading = false;
        int count = d->count();
        setDocument(std::move(d), s->path, s->name);
        auto bad = [count](const Obj& o) { return o.page < 0 || o.page >= count; };
        std::erase_if(s->objects, bad);
        std::erase_if(s->saved, bad);
        objects = committed = std::move(s->objects);
        saved = std::move(s->saved);
        assets = std::move(s->assets);
        nextId = std::max(1, s->nextId);
        neverSaved = s->neverSaved;
        // the copy is not byte for byte the file it came from: its bookmarks go by that one
        if (!s->markKey.empty()) {
            markKey = s->markKey;
            marks.clear();
            loadMarks();
        }
        fit = s->fit;
        zoom = fit ? fitZoom() : clampTo(s->zoom, 0.25f, 4.0f);
        scrollX = s->x;
        scrollY = s->y;
        sessionId = id;
        sessionHasCopy = true;
        updateTitle();
        toast(L"Recovered your unsaved edits");
    }, [this] { loading = false; });
}
