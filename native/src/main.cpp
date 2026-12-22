// Startup: settings, one process for all windows, "Open with" arguments, recovery and file dialogs.
#include "app.h"
#include "typewriter.h"
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

Settings settings;

constexpr uint32_t SETTINGS_VERSION = 2;

// before there were themes there was only light and dark
struct SettingsV1 {
    bool dark, darkPages;
    bool side;
    int sideTab;
    int winW, winH;
    Style text, draw, highlight;
};

void loadSettings() {
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    settings.theme = light ? THEME_PAPER : THEME_BLACK;
    Bytes data;
    if (!readFile(dataDir() + L"\\settings.bin", data)) return;
    Reader r(data);
    uint32_t version = r.value<uint32_t>(), size_ = r.value<uint32_t>();
    Settings s;
    if (version == SETTINGS_VERSION && size_ == sizeof(Settings)) s = r.value<Settings>();
    else if (version == 1 && size_ == sizeof(SettingsV1)) {
        SettingsV1 old = r.value<SettingsV1>();
        s.theme = old.dark ? THEME_BLACK : THEME_PAPER;
        s.darkPages = old.darkPages;
        s.side = old.side;
        s.sideTab = old.sideTab;
        s.winW = old.winW;
        s.winH = old.winH;
        s.text = old.text;
        s.draw = old.draw;
        s.highlight = old.highlight;
    } else return;
    if (!r.ok) return;
    s.theme = clampTo<int32_t>(s.theme, 0, THEME_COUNT - 1);
    s.sideTab = clampTo(s.sideTab, 0, 2);
    s.winW = clampTo(s.winW, 940, 8000);
    s.winH = clampTo(s.winH, 560, 5000);
    for (Style* st : { &s.text, &s.draw, &s.highlight }) {
        st->font = clampTo(st->font, 0, FONT_COUNT - 1);
        st->size = clampTo(st->size, 6.0f, 144.0f);
        st->width = clampTo(st->width, 1.0f, 30.0f);
    }
    settings = s;
}

void saveSettings() {
    Writer w;
    w.value(SETTINGS_VERSION);
    w.value((uint32_t)sizeof(Settings));
    w.value(settings);
    writeFileSafe(dataDir() + L"\\settings.bin", w.data.data(), w.data.size());
}

static std::wstring lastFile() { return dataDir() + L"\\last.txt"; }

void rememberLast(const std::wstring& path) {
    if (path.empty()) { DeleteFileW(lastFile().c_str()); return; }
    std::string bytes = utf8(path);
    writeFileSafe(lastFile(), bytes.data(), bytes.size());
}

std::wstring lastDocument() {
    Bytes data;
    if (!readFile(lastFile(), data)) return {};
    return wide(std::string(data.begin(), data.end()));
}

std::vector<std::wstring> chooseFiles(HWND owner, const wchar_t* filterName, const wchar_t* filter, bool many) {
    std::vector<std::wstring> out;
    Com<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return out;
    COMDLG_FILTERSPEC spec{ filterName, filter };
    dialog->SetFileTypes(1, &spec);
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | (many ? FOS_ALLOWMULTISELECT : 0));
    if (FAILED(dialog->Show(owner))) return out;
    Com<IShellItemArray> results;
    if (FAILED(dialog->GetResults(&results))) return out;
    DWORD n = 0;
    results->GetCount(&n);
    for (DWORD i = 0; i < n; i++) {
        Com<IShellItem> item;
        PWSTR path = nullptr;
        if (SUCCEEDED(results->GetItemAt(i, &item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) out.push_back(path);
        CoTaskMemFree(path);
    }
    return out;
}

std::wstring chooseSavePath(HWND owner, const std::wstring& folder, const std::wstring& name) {
    Com<IFileSaveDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return {};
    COMDLG_FILTERSPEC spec{ L"PDF", L"*.pdf" };
    dialog->SetFileTypes(1, &spec);
    dialog->SetDefaultExtension(L"pdf");
    dialog->SetFileName(name.c_str());
    Com<IShellItem> start;
    if (!folder.empty() && SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&start)))) dialog->SetFolder(start);
    if (FAILED(dialog->Show(owner))) return {};
    Com<IShellItem> item;
    PWSTR path = nullptr;
    std::wstring out;
    if (SUCCEEDED(dialog->GetResult(&item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) out = path;
    CoTaskMemFree(path);
    return out;
}

// into a window that has no document, otherwise into a new one
void openPath(const std::wstring& path) {
    Window* target = nullptr;
    for (Window* w : Window::all)
        if (!w->hasDocument() && IsWindowEnabled(w->hwnd)) { target = w; break; }
    if (!target) target = Window::create(false);
    if (!target) return;
    target->focus();
    target->openDocument(path);
}

/* ---------- one process: later launches hand their files to the first ---------- */
static LRESULT CALLBACK inboxProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_COPYDATA) {
        auto data = reinterpret_cast<COPYDATASTRUCT*>(l);
        auto text = new std::wstring(static_cast<const wchar_t*>(data->lpData), data->cbData / sizeof(wchar_t));
        // answered at once, so the other launch is not kept waiting on a password prompt
        PostMessageW(h, WM_APP_OPEN, 0, (LPARAM)text);
        return TRUE;
    }
    if (msg == WM_APP_OPEN) {
        std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(l));
        bool any = false;
        for (size_t from = 0; from < text->size();) {
            size_t to = text->find(L'\n', from);
            if (to == std::wstring::npos) to = text->size();
            std::wstring path = text->substr(from, to - from);
            from = to + 1;
            if (!path.empty() && fileExists(path)) { openPath(path); any = true; }
        }
        if (!any) Window::create(false);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);
    SetDllDirectoryW(L"");              // never load libraries from the folder of the document
    if (FAILED(OleInitialize(nullptr))) return 1;

    std::vector<std::wstring> files;
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        for (int i = 1; i < argc; i++)
            if (argv[i][0] != L'-' && endsWithPdf(argv[i])) {
                std::wstring path = fullPath(argv[i]);
                if (fileExists(path)) files.push_back(path);
            }
        LocalFree(argv);
    }

    std::string key = utf8(lower(dataDir()));
    std::wstring suffix = wide(sha256Hex(Bytes(key.begin(), key.end())).substr(0, 12));
    std::wstring inboxClass = L"" APP_ID "Inbox-" + suffix;
    HANDLE mutex = CreateMutexW(nullptr, TRUE, (L"Local\\" APP_ID "-" + suffix).c_str());
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        for (int attempt = 0; attempt < 50; attempt++, Sleep(100)) {
            HWND inbox = FindWindowExW(HWND_MESSAGE, nullptr, inboxClass.c_str(), nullptr);
            if (!inbox) continue;
            std::wstring text;
            for (auto& f : files) text += f + L"\n";
            DWORD process = 0;
            GetWindowThreadProcessId(inbox, &process);
            AllowSetForegroundWindow(process);
            COPYDATASTRUCT data{ 0, (DWORD)(text.size() * sizeof(wchar_t)), (PVOID)text.c_str() };
            SendMessageTimeoutW(inbox, WM_COPYDATA, 0, (LPARAM)&data, SMTO_ABORTIFHUNG, 5000, nullptr);
            break;
        }
        return 0;
    }

    WNDCLASSW wc{};
    wc.lpfnWndProc = inboxProc;
    wc.hInstance = instance;
    wc.lpszClassName = inboxClass.c_str();
    RegisterClassW(&wc);
    CreateWindowExW(0, inboxClass.c_str(), L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);

    loadSettings();
    // edits left behind by a crash or a shutdown
    std::wstring sessions = dataDir(L"sessions");
    for (auto& file : listFiles(sessions, L"*.edits"))
        if (Window* w = Window::create(Window::all.empty())) w->restoreSession(file);
    for (auto& copy : listFiles(sessions, L"*.pdf"))
        if (!fileExists(copy.substr(0, copy.size() - 4) + L".edits")) DeleteFileW(copy.c_str());
    DeleteFileW((sessions + L"\\*.tmp").c_str());

    for (auto& f : files) {
        if (Window::all.empty()) Window::create(true);
        openPath(f);
    }
    // started on its own: carry on with the document that was open last time
    if (Window::all.empty()) {
        Window* first = Window::create(true);
        std::wstring last = lastDocument();
        // closed while typing: back to the sheet; otherwise to the last document
        if (first && Typewriter::shared().active) first->startTyping();
        else if (!last.empty() && fileExists(last)) openPath(last);
    }
    if (Window::all.empty()) return 1;

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (mutex) CloseHandle(mutex);
    OleUninitialize();
    return 0;
}
