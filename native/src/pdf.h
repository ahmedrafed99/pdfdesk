// Everything that talks to PDFium: documents, pages, rendering, saving the edits and merging.
#pragma once
#include "model.h"
#include <fpdfview.h>
#include <fpdf_doc.h>
#include <fpdf_edit.h>
#include <fpdf_formfill.h>
#include <fpdf_ppo.h>
#include <fpdf_save.h>
#include <fpdf_text.h>
#include <list>
#include <map>

struct PageSize { float w = 612, h = 792; };

struct OutlineItem {
    std::wstring title;
    int depth = 0;
    int page = -1;
    std::string url;
};

struct Rect { float x0, y0, x1, y1; };

class Document {
public:
    struct Page {
        int index;
        FPDF_PAGE page;
        FPDF_TEXTPAGE text;
    };

    // needPassword is set when the file wants a (different) password
    static std::unique_ptr<Document> open(Bytes bytes, const std::string& password, bool& needPassword, std::wstring& error);
    ~Document();

    const Bytes& bytes() const { return data; }
    // the hash of the file as it was opened, which bookmarks and the reading place go by
    const std::string& key() const { return opened; }
    // takes what PDF Desk saved as editable out of the document again; pictures join the assets
    std::vector<Obj> liftMarks(Assets& assets);
    const std::string& password() const { return pass; }
    int count() const { return (int)sizes.size(); }
    PageSize size(int i) const { return sizes[i]; }
    float widest() const;
    FPDF_DOCUMENT handle() const { return doc; }

    // a few recently used pages stay loaded
    Page* page(int i);
    void trim(size_t keep = 4);

    // renders the part of page i that starts at (x, y) of its pageW x pageH pixel image
    bool render(int i, int pageW, int pageH, int x, int y, Image& out);

    // view points <-> PDF user space (covers page rotation and crop offsets)
    void toPdf(int i, float vx, float vy, double& px, double& py);
    Rect toView(int i, double left, double top, double right, double bottom);

    // where page i shows pictures, in view points; a scan (one mostly white picture over the whole page) does not count
    const std::vector<Rect>& pictures(int i);

    int charAt(int i, float vx, float vy, float tolerance);
    // first and last character of the word or line holding character "at"; first is -1 on blank space
    std::pair<int, int> wordAt(int i, int at);
    std::pair<int, int> lineAt(int i, int at);
    std::vector<Rect> textRects(int i, int start, int count);
    std::wstring textOf(int i, int start, int count);
    std::vector<std::pair<int, int>> find(int i, const std::wstring& query);

    // target page, or -1 and a web address
    bool linkAt(int i, float vx, float vy, int& target, std::string& url);
    std::vector<OutlineItem> outline();

private:
    Document() = default;
    Bytes data;
    std::string pass, opened;
    FPDF_DOCUMENT doc = nullptr;
    FPDF_FORMHANDLE form = nullptr;
    FPDF_FORMFILLINFO formInfo{};
    std::vector<PageSize> sizes;
    std::list<Page> loaded;     // most recently used first
    std::map<int, std::vector<Rect>> pictureCache;
    void close(Page& p);
    bool load();                // from data
    void unload();
};

void initPdfium();

// the document with the objects added to it; keeps the original's password protection. Engraved: they become
// part of the pages. Otherwise PDF Desk can lift them out and change them again
bool buildPdf(Document& source, const std::vector<Obj>& objects, const Assets& assets, Bytes& out, std::wstring& error,
              bool engraved = false);

struct MergeInput {
    const Bytes* bytes;
    std::string password;
    int rotation;
};
bool blankPdf(int pages, PageSize size, Bytes& out);
bool mergePdfs(const std::vector<MergeInput>& inputs, Bytes& out, std::wstring& error);
// puts the added files into base before its page "at" (count() for the end). The base keeps its
// table of contents, links and password; its rotation field is not used
bool insertPdfs(const MergeInput& base, const std::vector<MergeInput>& added, int at, Bytes& out, std::wstring& error);
// for each page of the result, the file it came from. pages: per file; at: where the others were inserted
// into the first one, or -1 when the files simply follow each other
std::vector<int> pageOwners(const std::vector<int>& pages, int at);
