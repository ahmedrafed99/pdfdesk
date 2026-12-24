// The application window. One process, one window per document, drawn with Direct2D.
// window.cpp: frame, input   toolbar.cpp: top bar and menu   rails.cpp: tool and navigation rails   stylebar.cpp: tool options
// editor.cpp: pages and editing   reader.cpp: side panel, find, print   icons.cpp: button icons   cursors.cpp: tool pointers
// home.cpp: the home screen   recent.cpp: the files opened lately
// signatures.cpp   merge.cpp   merge_preview.cpp   selection_bar.cpp   session.cpp: autosave and recovery   main.cpp: startup and settings
// theme.cpp: colours, fonts, paper and pencil, the theme chooser
// typing.cpp: the typewriter (see typewriter.h)
#pragma once
#include "outline.h"
#include <windowsx.h>
#include <functional>
#include <optional>
#include <set>

constexpr UINT WM_APP_RENDER = WM_APP + 1;
constexpr UINT WM_APP_OPEN = WM_APP + 2;
constexpr UINT WM_APP_FETCH = WM_APP + 3;       // the typewriter download moved on
enum : UINT_PTR { TIMER_TOAST = 1, TIMER_AUTOSAVE, TIMER_ARMED, TIMER_FIND, TIMER_TIP, TIMER_SEARCH, TIMER_PLACE, TIMER_PREVIEW, TIMER_TYPED, TIMER_FRESH };

enum class Mode { View, Home, Merge, Type };   // a document with its tools, the home screen, the merge screen or the typewriter
enum class Tool : int32_t { Select, Text, Draw, Highlight, Erase };
enum class Icon { Select, Highlight, Draw, Text, Erase, Picture, Sign, Pages, Contents, Bookmark, Find, Undo, Redo, Up, Down, Plus, Minus, Copy, Trash, Full, Home,
                  Back, Save, NewSheet, Sound, Muted, Font, Swap, Light, Zoom };

constexpr float BAR = 53;                // height of the top bar
constexpr float RAIL = 52;               // width of the rails left and right of a document
constexpr float SIDE = 210;              // width of the side panel
inline constexpr uint32_t MARKERS[] = { 0xffd60a, 0x3fbf72, 0x4c93e6, 0xdf63a4 };    // highlighter colours

using D2D1::ColorF;
using Box = D2D1_RECT_F;
inline Box box(float x, float y, float w, float h) { return { x, y, x + w, y + h }; }
inline bool inside(const Box& b, Pt p) { return p.x >= b.left && p.x < b.right && p.y >= b.top && p.y < b.bottom; }
inline float widthOf(const Box& b) { return b.right - b.left; }
inline float heightOf(const Box& b) { return b.bottom - b.top; }
template <class T> T clampTo(T v, T lo, T hi) { return std::max(lo, std::min(hi, v)); }

struct Style {
    uint32_t color;
    int32_t font;
    float size;
    bool bold;
    float width;
};

enum { THEME_PAPER, THEME_PENCIL, THEME_NIGHT, THEME_BLACK, THEME_COUNT };
constexpr int FIRST_FONT_RESOURCE = 101, LAST_FONT_RESOURCE = 104;     // see res/app.rc
constexpr int PREVIEW_MINIMAL = 201, PREVIEW_CLASSIC = 202;
constexpr const wchar_t* UI_FONT = L"Literata";                        // of buttons and menus

struct Settings {
    int32_t theme = THEME_PAPER;
    bool darkPages = true;                  // whether a dark theme darkens the pages too
    bool side = false;
    int sideTab = 0;
    int winW = 1200, winH = 860;
    Style text{ 0x111111, 0, 16, false, 2 };
    Style draw{ 0x1d3fbf, 0, 16, false, 2 };
    Style highlight{ 0xffd60a, 0, 16, false, 14 };
};
extern Settings settings;
void loadSettings();
void saveSettings();

struct Theme {
    const wchar_t* name;
    bool dark;
    int grain;                              // strength of the paper texture
    uint32_t back, bar, border, text, muted, field, hover, accent, accentHover, onAccent, page, side;
    uint32_t ink;                           // printed text on the page
    uint32_t on, mark, edge, well, thumb;   // indicators, reading marks, hovered outlines, sunken areas, scrollbars
    uint32_t select, found, foundAt;        // text selection and find
    uint32_t toast, toastInk, scrim;
};
const Theme& themeAt(int index);
const Theme& palette();                     // of the chosen theme
bool pagesInverted();
bool pagesToned();
bool pencilTheme();
IDWriteFontCollection* uiCollection();
uint32_t blend(uint32_t color, uint32_t with, int by);     // by 0..255: how far towards the other colour
uint32_t inkColor(uint32_t color);          // how something written or drawn looks on screen
void toneImage(Image& img, const std::vector<RECT>& pictures, int originX, int originY, bool textured);
Image pencilTooth();

// icons.cpp: the lines of an icon, in a square of the given size from that corner
void strokeIcon(ID2D1RenderTarget* target, ID2D1Brush* ink, Icon icon, D2D1_POINT_2F corner, float size, float width);
HCURSOR toolCursor(Icon icon, float scale);    // cursors.cpp; scale: device pixels per DIP

struct Hit {
    Box r;
    std::function<void(Pt)> down;
    std::wstring tip;
    LPCWSTR cursor;
};

struct Drag {
    std::function<void(Pt)> move, up;
    bool marking = false;                  // a highlighter swipe over text, shown in its colour as it goes
    explicit operator bool() const { return move || up; }
};

enum ButtonFlags { PRIMARY = 1, ACTIVE = 2, DISABLED = 4, DANGER = 8, FLAT = 16, SMALL = 32 };
enum class Align { Left, Center, Right };

struct EditBox {
    HWND hwnd = nullptr;
    RECT at{};
    bool shown = false, used = false;
};

struct Tile {
    ID2D1Bitmap* bitmap = nullptr;
    float scale = 0;
    int x = 0, y = 0, w = 0, h = 0;     // region of the page, in device pixels
};

struct Mark { int page; std::wstring label; };
struct FindHit { int page, start, count; };
struct TextPos { int page = -1, at = 0; };

struct SignatureFile { std::wstring path, name; Image image; ID2D1Bitmap* bitmap = nullptr; };

// only the path is kept: the file is read again when merging, so a long list costs little memory
struct MergeItem {
    std::wstring path, name;
    std::string password;
    size_t size = 0;
    int pages = 0, rotation = 0;
    Image preview;
    ID2D1Bitmap* thumb = nullptr;
    bool current = false;               // the document open in this window: taken from memory, edits included
    int tag = 0;                        // which colour marks its pages in the preview
};
uint32_t tagColor(int tag);             // merge_preview.cpp

// the merged result as it is shown beside the list (merge_preview.cpp)
struct MergePreview {
    std::unique_ptr<Document> doc;
    std::wstring built, error;          // the list it was built from
    std::vector<int> owners;            // for each page, the item of the list it came from
    std::map<int, ID2D1Bitmap*> pages;  // of those on screen
    std::vector<int> wanted;
    Box pane{};
    float scroll = 0, width = 0;
    int enlarged = -1, largePage = -1;
    int current = 0;                    // the page being looked at
    ID2D1Bitmap* large = nullptr;
    PageSize largeSize;
    void drop();                        // the pictures, not the document
};

// recent.cpp
struct Recent {
    std::wstring path;
    int page = 1, count = 0;
};
const std::vector<Recent>& recentFiles();                  // newest first
void addRecent(const std::wstring& path, int page, int count);
void updateRecent(const std::wstring& path, int page);
void forgetRecent(const std::wstring& path);
std::wstring coverFile(const std::wstring& path);          // where the picture of its first page is kept

// the colour picker while it is open (colorpicker.cpp)
struct ColorPicker {
    bool open = false, mixing = false;      // mixing: making a colour of one's own
    Pt at;
    uint32_t current = 0;
    std::function<void(uint32_t)> apply;
    float h = 0, s = 0, v = 0;
};

class Window {
public:
    static Window* create(bool restoreMerge);
    static std::vector<Window*> all;
    HWND hwnd = nullptr;

    bool hasDocument() const { return doc || loading; }
    void openDocument(const std::wstring& path);
    void focus();
    void restoreSession(const std::wstring& file);
    void themeChanged();
    void startTyping();                    // typing.cpp
    void chooseTypewriter();               // typewriter_picker.cpp

    void toast(const std::wstring& message, bool error = false);

private:
    /* ----- frame (window.cpp) ----- */
    ID2D1HwndRenderTarget* rt = nullptr;
    bool accelerated = false;              // only the typewriter draws with the graphics card
    ID2D1SolidColorBrush* brush = nullptr;
    float scale = 1;                       // device pixels per DIP
    float W = 0, H = 0;
    std::vector<Hit> hits;
    Drag drag;
    Pt mouse{ -1, -1 };
    std::wstring tip;
    Box tipFor{};
    bool tipVisible = false;
    std::wstring toastText;
    bool toastError = false;
    std::wstring armedKey;
    Mode mode = Mode::View;
    bool menuOpen = false;
    bool fullscreen = false;
    WINDOWPLACEMENT placement{};
    EditBox pageEdit, findEdit, nameEdit, passEdit, markEdit, afterEdit, hexEdit;
    HFONT editFont = nullptr;
    HBRUSH editBrush = nullptr;

    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK editProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    LRESULT handle(UINT, WPARAM, LPARAM);
    bool ensureTarget();
    void dropTarget();
    void paint();
    void invalidate() { InvalidateRect(hwnd, nullptr, FALSE); }

    void fill(const Box& b, uint32_t color, float radius = 0, float alpha = 1);
    void stroke(const Box& b, uint32_t color, float radius = 0, float width = 1, bool dashed = false);
    void label(const std::wstring& s, const Box& b, uint32_t color, Align align = Align::Center, float size = 13, bool bold = false);
    float measure(const std::wstring& s, float size = 13, bool bold = false);
    // returns the colour its content is drawn in
    uint32_t button(const Box& b, const std::wstring& text, int flags, std::function<void()> action, const std::wstring& tip = L"");
    void gradient(const Box& b, const std::vector<D2D1_GRADIENT_STOP>& stops, bool vertical);
    void onClick(const Box& b, std::function<void()> action, const std::wstring& tip = L"", bool enabled = true);
    void iconButton(const Box& b, Icon icon, int flags, std::function<void()> action, const std::wstring& tip);
    void paintIcon(Icon icon, const Box& b, uint32_t color);
    void hit(const Box& b, std::function<void(Pt)> down, const std::wstring& tip = L"", LPCWSTR cursor = IDC_HAND);
    void slider(const Box& b, float value, float lo, float hi, std::function<void(float, bool)> change,
                std::optional<uint32_t> ink = {});     // a colour of its own, where the theme's would not show
    void scrollbar(const Box& track, float content, float view, float& scroll);
    void place(EditBox& e, const Box& b);
    HWND makeEdit(EditBox& e, DWORD style);
    std::wstring textIn(const EditBox& e) const;
    // true on the second press within a few seconds
    bool confirmTwice(const std::wstring& key);

    void paintToolbar();
    void paintMainRow();
    void paintPageBox(float left, float right, int page, int count);    // "Page [n] / count", centred if there is room
    void showPageNumber(const Box& field, int page);                    // the field a page number is typed into
    void paintToolRail();                  // rails.cpp
    void paintNavRail();
    void paintStyleBar();                  // stylebar.cpp
    void paintObjectBar();                 // the one under an object
    std::vector<int> fresh;                // what was just drawn, and is not selected
    Pt freshAt{};                          // where the pointer was then
    Box freshArea{};                       // it and its bar, on screen
    DWORD freshSince = 0;
    void justMade(std::vector<int> ids);
    void forgetFresh();
    void reachFresh(Pt p);                 // the pointer moved: far off dismisses the bar
    std::vector<int> barTargets();
    void chooseFont(int current);
    void resizeText(float by);             // the selected text
    ColorPicker picker;                    // colorpicker.cpp
    void openPicker(Pt at, uint32_t current, std::function<void(uint32_t)> apply);
    void closePicker();
    void pickColor(uint32_t color);
    void addMixedColor();
    void typedHex();
    void paintPicker();
    void paintMenu();
    void swatch(Pt centre, uint32_t color, bool on, std::function<void()> action);
    bool looksOpen = false;                 // the theme chooser
    void paintLooks();                      // theme.cpp
    void setLook(int theme);
    ID2D1BitmapBrush* toothBrush = nullptr;
    ID2D1Layer* pencilLayer = nullptr;
    bool beginPencil(const Box& page);
    void makeEditFont();
    void paintToast();
    void paintTip();
    void mouseDown(Pt p);
    void mouseMove(Pt p);
    void mouseUp(Pt p);
    void wheel(float delta, bool horizontal, Pt p);
    bool key(WPARAM vk);
    void character(wchar_t c);
    void toggleFullscreen();
    void setMode(Mode m);

    /* ----- password prompt ----- */
    std::wstring passPrompt;
    std::function<void(const std::string*)> passDone;
    void askPassword(const std::wstring& message, std::function<void(const std::string*)> done);
    void answerPassword(bool ok);
    void paintPassword();
    void loadWithPassword(std::shared_ptr<Bytes> bytes, const std::wstring& name, const std::string& password,
                          std::function<void(std::unique_ptr<Document>)> done, std::function<void()> failed);

    /* ----- document and editing (editor.cpp) ----- */
    std::unique_ptr<Document> doc;
    bool loading = false;
    std::wstring docPath, docName;
    std::vector<Obj> objects, committed, saved;
    std::vector<std::vector<Obj>> undoStack, redoStack;
    Assets assets;
    std::map<int, ID2D1Bitmap*> assetBitmaps;
    std::map<int, Tile> tiles;
    std::vector<double> offsets;           // summed page heights, in points
    int nextId = 1;
    int selected = 0, editing = 0;
    size_t caret = 0, anchor = 0;
    Tool tool = Tool::Select;
    float zoom = 1, scrollX = 0, scrollY = 0;
    bool fit = true;
    bool renderQueued = false;
    Box view{};                            // where the pages are shown
    Obj stroking;                          // the line being drawn

    void setDocument(std::unique_ptr<Document> d, const std::wstring& path, const std::wstring& name);
    void closeDocument();
    void chooseAndOpen();
    bool neverSaved = false;               // a merge result that exists nowhere on disk yet
    bool dirty() const { return doc && (neverSaved || objects != saved); }
    void updateTitle();
    Obj* byId(int id);
    void commit();
    void changed();
    void undo(bool redo);
    float pageTop(int i) const;
    Box pageBox(int i) const;
    float contentW() const;
    float contentH() const;
    void clampScroll();
    int currentPage() const;
    int pageAt(Pt p) const;
    Pt toPage(int i, Pt p) const;
    float fitZoom() const;
    void setZoom(float z, bool toFit = false, const Pt* around = nullptr);
    void goToPage(int i);
    void scrollBy(float dx, float dy);
    void paintPages();
    bool viewing() const { return doc && mode == Mode::View; }   // the pages are on screen
    float homeScroll = 0;                  // home.cpp
    std::map<std::wstring, ID2D1Bitmap*> covers;
    void paintHome();
    void paintCover(const std::wstring& path, const Box& area);
    void noteOpened();
    void openRecent(const std::wstring& path);
    void renderOne();
    void queueRender();
    bool tileCovers(int i, RECT& need) const;
    void dropTiles();
    void paintObject(const Obj& o, const Box& page);
    ID2D1Bitmap* upload(const Image& img);
    ID2D1Bitmap* assetBitmap(int id);
    void tonePage(Document& d, Image& img, int page, int pageW, int pageH, int x, int y);
    bool onPicture(const Obj& o);
    Box objectBox(const Obj& o) const;     // page points
    int objectAt(int page, Pt p, bool drawingsOnly = false);
    void pagePress(Pt p);
    void markPress(int page, Pt at);       // a press with the highlighter
    bool overText(int page, Pt at);
    bool hasText(int page);
    void toggleMarking();
    // toggle: the same colour a second time takes the highlight off, and the text stays selected
    void highlightSelection(bool toggle = false);
    std::vector<std::pair<int, Rect>> selectedLines();         // page and box of each selected line
    // the highlight colour covering all of these lines
    std::optional<uint32_t> markedColor(const std::vector<std::pair<int, Rect>>& lines) const;
    // these three change the given objects: the document's own, or a copy of them shown during a swipe
    void addMark(std::vector<Obj>& to, int page, float x0, float x1, float middle, float width, uint32_t color);
    void cutMarks(std::vector<Obj>& from, const std::vector<std::pair<int, Rect>>& lines);
    // puts these lines in this colour; nothing when they have it already and `toggle` is off
    void markLines(std::vector<Obj>& list, const std::vector<std::pair<int, Rect>>& lines, uint32_t color, bool toggle);
    void addStroke(std::vector<Obj>& to, Obj o);   // points in page coordinates
    void selectionOutline(const Box& b);
    void pageDouble(Pt p);
    void startStroke(int page, Pt at);
    void startMove(int page, Pt at, int id);
    void startResize(int page, Pt at);
    void startErase(Pt at);
    void select(int id);
    void removeObject(int id);
    void duplicate();
    void deleteSelected();
    void setTool(Tool t);
    Style* defaultStyle();
    void applyStyle(const std::function<void(Style&)>& defaults, const std::function<void(Obj&)>& object, bool final);
    void startEditing(int id);
    void finishEditing();
    void editKey(WPARAM vk);
    void editInsert(const std::wstring& s);
    size_t caretFromPoint(const Obj& o, Pt p);
    void paintCaret(const Obj& o, IDWriteTextLayout* layout, const Box& page);
    void chooseImage();
    void addImage(const Bytes& file, const Pt* at, int page);
    void placeImage(Bytes file, int pw, int ph, float widthShare, const Pt* at, int page);
    void pasteImage();
    void drop(HDROP files);
    void save(bool engraved = false);

    /* ----- reading (reader.cpp) ----- */
    OutlineTree contents;
    std::vector<Mark> marks;
    std::wstring markKey;
    int renaming = -1;
    std::map<int, ID2D1Bitmap*> thumbs;
    std::vector<int> wantedThumbs;
    float sideScroll = 0, sideContent = 0;
    int sidePage = -1;
    bool findOpen = false;
    std::wstring query;
    std::vector<FindHit> found;
    int foundAt = -1, searching = -1, searchFrom = 0;
    TextPos selA, selB;

    void readerOpened();
    void readerClosed();
    float sideWidth() const { return doc && settings.side ? SIDE : 0.0f; }
    Box viewArea() const { return { RAIL, BAR, W - RAIL - sideWidth(), H }; }     // where a document's pages go
    void showPanel(int tab);               // opens that tab of the side panel, or closes it
    void paintSidebar(float top);
    void openEntry(int i);                 // of the contents
    void renderThumb();
    void toggleMark(int page);
    bool marked(int page) const;
    void loadMarks();
    void saveMarks(const std::wstring& keyName);
    void finishRename(bool keep);
    void openFind();
    void closeFind();
    void startSearch();
    void searchMore();
    void stepFind(int by);
    void showHit();
    void paintFindBar(float top);
    void paintHighlights(int page, const Box& b);
    void startTextSelection(int page, Pt at);
    // the characters a press takes: one, or the whole word or line after a second or third click
    std::pair<int, int> clickedSpan(int page, int at);
    int clicks = 0;                        // presses in quick succession at one spot: 1, 2 or 3
    DWORD clickTime = 0;
    Pt clickAt{};
    void countClick(Pt p);
    bool hasTextSelection() const;
    void selectAll();                      // the text of every page
    void copyText();
    std::wstring selectedText();

    /* ----- choices beside selected text (selection_bar.cpp) ----- */
    std::optional<Pt> barAt;              // set by a right click
    void paintSelectionBar();
    void showSelectionBarAt(Pt p);
    void findSelection();
    void followLink(int page, const std::string& url);
    void print();

    /* ----- reading position (reader.cpp) ----- */
    float placeSeen[3]{};                  // scroll and zoom when last looked at
    void watchPlace();
    void savePlace(const std::wstring& keyName);
    void restorePlace();

    /* ----- signatures (signatures.cpp) ----- */
    bool signOpen = false;
    int signTab = 0;
    std::vector<SignatureFile> signatures;
    Image signSource, signResult;
    ID2D1Bitmap* signPreview = nullptr;
    bool signClean = true;
    float signStrength = 50, signScroll = 0;
    std::vector<std::vector<Pt>> padStrokes;
    uint32_t padInk = 0x111111;
    void openSignatures();
    void closeSignatures();
    void loadSignatures();
    void paintSignatures();
    void chooseSignatureImage(const std::wstring& path);
    void useSignatureFile(const Bytes& file, const std::wstring& name);
    void processSignature();
    void saveSignature();

    /* ----- merge (merge.cpp) ----- */
    std::vector<std::unique_ptr<MergeItem>> items;
    float mergeScroll = 0;
    std::wstring mergeStatus;
    int mergeState = 0;                    // 0 none, 1 done, 2 failed
    int dragging = -1;
    bool mergeTouched = false;
    std::wstring mergeFor;                 // the document (its key) the list was started from
    int insertWhere = 0;                   // added files go: 0 at the end, 1 at the start, 2 after a page
    int afterPage = 1;
    bool hasCurrent() const { return !items.empty() && items[0]->current; }
    void startMergeFromDocument();
    void forgetCurrentItem();
    void paintMergeCard(size_t i, float left, float y, float width, float first);
    float paintInsertChoice(float left, float y, float width, float top);
    void addToMerge(const std::vector<std::wstring>& paths);
    void addItems(std::vector<std::wstring> paths, size_t next);
    void appendItem(const std::wstring& path, Document& d, int rotation);
    void chooseMergeFiles();
    void paintMerge(float top);
    void merge(bool thenEdit);
    bool buildMerged(Bytes& out, std::string& password, std::wstring& error);
    int insertAt() const;                  // the page of the current document the added files go before

    /* ----- merge preview (merge_preview.cpp) ----- */
    MergePreview preview;
    std::wstring previewKey() const;
    void buildPreview();
    void closePreview();
    void paintPreview(const Box& pane);
    void paintPreviewPage(int i, const Box& b);
    void paintEnlarged();
    float previewOffset(int page) const;   // how far down the preview the page starts
    void goToPreviewPage(int page);
    void renderPreview();
    void saveMergeList();
    void restoreMergeList();
    void clearMerge();

    /* ----- choosing a typewriter (typewriter_picker.cpp) ----- */
    bool typewriterPicker = false;
    ID2D1Bitmap* typewriterShots[2]{};
    void paintTypewriterPicker();
    void takeTypewriter(bool classic);
    void dropTypewriterShots();

    /* ----- typewriter (typing.cpp) ----- */
    void leaveTyping();
    void paintTyping();
    void paintTypingControls();            // typewriter_dock.cpp
    bool lightPanel = false;               // the beam's sliders are open
    double quietSince = 0;                 // when typing sent the controls away; 0: they are there
    void quieten();
    bool typingKey(WPARAM vk);
    void typed(wchar_t c);
    void saveTyped();

    /* ----- autosave (session.cpp) ----- */
    std::wstring sessionId = uniqueId();
    bool sessionHasCopy = false;
    void scheduleAutosave() { SetTimer(hwnd, TIMER_AUTOSAVE, 400, nullptr); }
    void autosave();
    void dropSession();

    ~Window();
};

/* ----- dialogs and shell (main.cpp) ----- */
std::vector<std::wstring> chooseFiles(HWND owner, const wchar_t* filterName, const wchar_t* filter, bool many);
std::wstring chooseSavePath(HWND owner, const std::wstring& folder, const std::wstring& name);
void openPath(const std::wstring& path);
// the document that is opened again at the next start; an empty path forgets it
void rememberLast(const std::wstring& path);
std::wstring lastDocument();
