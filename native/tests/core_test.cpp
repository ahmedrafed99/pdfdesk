// Headless tests of the PDF core. Built and run by: tools/build-native.ps1 -Test (from the repo root).
#include "outline.h"
#include <cstdio>

static int failures = 0;
static void check(const char* name, bool ok) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) failures++;
}

static std::unique_ptr<Document> open(Bytes bytes, const std::string& password = "") {
    bool need = false;
    std::wstring error;
    return Document::open(std::move(bytes), password, need, error);
}

static std::wstring text(Document& d, int page) {
    Document::Page* p = d.page(page);
    return p ? d.textOf(page, 0, FPDFText_CountChars(p->text)) : L"";
}
static bool has(Document& d, int page, const wchar_t* what) { return text(d, page).find(what) != std::wstring::npos; }

int wmain() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Bytes plain, restricted, locked;
    bool found = readFile(L"native\\tests\\data\\plain.pdf", plain) && readFile(L"native\\tests\\data\\restricted.pdf", restricted)
        && readFile(L"native\\tests\\data\\password.pdf", locked);
    check("fixtures found (run from the repo root)", found);
    if (!found) return 1;

    auto d = open(plain);
    check("opens", d && d->count() == 3);
    check("text", d && has(*d, 0, L"Sample page 1"));
    check("find", d && d->find(2, L"ZEBRA").size() == 1 && d->find(0, L"zebra").empty());
    auto picked = [&](std::pair<int, int> span) {
        return span.first < 0 ? std::wstring() : d->textOf(0, span.first, span.second - span.first + 1);
    };
    int fox = d && !d->find(0, L"quick").empty() ? d->find(0, L"quick")[0].first : -1;
    check("a word is picked whole", picked(d->wordAt(0, fox + 2)) == L"quick");
    check("a line is picked whole", picked(d->lineAt(0, fox + 2)) == L"the quick brown fox");
    check("the first line stops at its end", picked(d->lineAt(0, 0)) == L"Sample page 1");
    check("a space is not a word", d->wordAt(0, fox - 1).first < 0);
    auto outline = d->outline();
    check("contents", outline.size() == 1 && outline[0].title == L"Second page" && outline[0].page == 1);
    OutlineTree tree;
    auto entry = [](int depth) { OutlineItem item; item.depth = depth; return item; };
    tree.reset({ entry(0), entry(0), entry(1), entry(2), entry(0) });
    check("contents start folded", tree.rows() == std::vector<int>({ 0, 1, 4 }));
    tree.toggle(1);
    check("unfolding shows one level", tree.rows() == std::vector<int>({ 0, 1, 2, 4 }));
    tree.toggle(2);
    tree.toggle(1);
    tree.toggle(1);
    check("inner levels are remembered", tree.rows() == std::vector<int>({ 0, 1, 2, 3, 4 }));
    tree.reset({ entry(0), entry(1), entry(2), entry(1) });
    check("a lone top entry starts open", tree.rows() == std::vector<int>({ 0, 1, 3 }));
    check("pages of files that follow each other", pageOwners({ 2, 1 }, -1) == std::vector<int>({ 0, 0, 1 }));
    check("pages inserted into a document", pageOwners({ 3, 1, 1 }, 1) == std::vector<int>({ 0, 1, 2, 0, 0 }));
    Bytes alone;
    std::wstring why;
    check("one file can be previewed", mergePdfs({ { &plain, "", 0 } }, alone, why));
    int target = -1;
    std::string url;
    check("web link", d->linkAt(0, 100, 142, target, url) && url == "https://example.com/");
    double px, py;
    d->toPdf(0, 100, 142, px, py);
    check("view to PDF coordinates", std::abs(px - 100) < 0.1 && std::abs(py - 650) < 0.1);

    Image img;
    img.w = img.h = 200;
    check("renders", d->render(0, 612, 792, 50, 60, img) && std::any_of(img.px.begin(), img.px.end(), [](uint8_t v) { return v < 100; }));

    bool need = false;
    std::wstring error;
    check("asks for a password", !Document::open(locked, "", need, error) && need);
    check("rejects a wrong password", !Document::open(locked, "nope", need, error) && need);
    check("opens with the password", open(locked, "secret") != nullptr);

    // every kind of object, including text the standard fonts cannot hold
    std::vector<Obj> objects;
    Obj t;
    t.id = 1; t.x = 80; t.y = 300; t.size = 18; t.text = L"Added café €5\nsecond line";
    objects.push_back(t);
    Obj arabic = t;
    arabic.id = 2; arabic.y = 400; arabic.text = L"مرحبا";
    objects.push_back(arabic);
    Obj line;
    line.id = 3; line.kind = Kind::Draw; line.x = 100; line.y = 500; line.w = line.bw = 200; line.h = line.bh = 20;
    line.width = 14; line.color = 0xFF0000; line.highlight = true; line.points = { { 7, 10 }, { 100, 10 }, { 193, 10 } };
    objects.push_back(line);
    Assets assets;
    Image square;
    square.w = square.h = 40;
    square.px.assign(40 * 40 * 4, 0);
    for (size_t i = 0; i < square.px.size(); i += 4) { square.px[i + 1] = 255; square.px[i + 3] = 255; }
    Bytes png, jpg;
    check("encodes images", encodeImage(square, false, png) && encodeImage(square, true, jpg) && isJpeg(jpg));
    assets[1] = { png, 40, 40 };
    assets[2] = { jpg, 40, 40 };
    for (int a = 1; a <= 2; a++) {
        Obj o;
        o.id = 3 + a; o.kind = Kind::Image; o.asset = a; o.page = 1; o.x = 100.0f * a; o.y = 200; o.w = o.h = 50;
        objects.push_back(o);
    }

    Bytes out;
    check("saves edits", buildPdf(*d, objects, assets, out, error, true));
    auto saved = open(out);
    check("saved text is real text", saved && has(*saved, 0, L"Added café €5") && has(*saved, 0, L"second line"));
    check("original text kept", saved && has(*saved, 0, L"Sample page 1"));
    auto pixel = [](Document& doc, int page, int x, int y) {
        Image p;
        p.w = p.h = 1;
        doc.render(page, 612, 792, x, y, p);
        return (p.px[2] << 16) | (p.px[1] << 8) | p.px[0];
    };
    check("highlight is drawn", saved && pixel(*saved, 0, 250, 510) != 0xFFFFFF && (pixel(*saved, 0, 250, 510) >> 16) > 240);
    check("pictures are located", saved && std::any_of(saved->pictures(1).begin(), saved->pictures(1).end(),
          [](const Rect& r) { return r.x0 <= 125 && r.x1 > 125 && r.y0 <= 225 && r.y1 > 225 && r.x1 - r.x0 < 300; }));
    check("a page without pictures has none", d && d->pictures(0).empty());
    check("PNG image is placed", saved && pixel(*saved, 1, 125, 225) == 0x00FF00);
    check("JPEG image is placed", saved && ((pixel(*saved, 1, 225, 225) >> 8) & 255) > 240);
    bool ink = false;
    for (int x = 80; saved && x < 130 && !ink; x++)
        for (int y = 402; y < 420; y++) ink = ink || pixel(*saved, 0, x, y) != 0xFFFFFF;
    check("non-Latin text is drawn", ink);

    auto holds = [](const Bytes& file, const char* what) {
        return std::search(file.begin(), file.end(), what, what + strlen(what)) != file.end();
    };
    check("an engraved copy has nothing to lift", saved && !holds(out, "PDFDeskMark"));

    // saved the ordinary way, everything can be taken out again after reopening
    check("saves editable edits", buildPdf(*d, objects, assets, out, error));
    saved = open(out);
    check("which other readers see", saved && pixel(*saved, 1, 125, 225) == 0x00FF00 && pixel(*saved, 0, 250, 510) != 0xFFFFFF);
    bool typed = false;
    for (int x = 80; saved && x < 140 && !typed; x++)
        for (int y = 300; y < 320; y++) typed = typed || pixel(*saved, 0, x, y) != 0xFFFFFF;
    check("text included", typed);
    auto again = open(out);
    const std::string key = again ? again->key() : "";
    Assets kept;
    auto lifted = again ? again->liftMarks(kept) : std::vector<Obj>();
    check("everything can be edited after reopening", lifted == objects);
    check("pictures come back whole",kept.size() == 2 && kept[1].file == png && kept[2].file == jpg);
    check("and are no longer part of the page", again && pixel(*again, 0, 250, 510) == 0xFFFFFF);
    check("the rest of the page stays", again && has(*again, 0, L"Sample page 1") && again->key() == key);
    check("nothing is lifted twice", again && open(again->bytes())->liftMarks(kept).empty());
    Bytes resaved;
    check("saves the lifted things again", again && buildPdf(*again, lifted, kept, resaved, error)
          && open(resaved)->liftMarks(kept).size() == objects.size());
    check("without piling up", again && resaved.size() < out.size() * 3 / 2);
    check("and an engraved copy of them holds no trace of the marks",
          again && buildPdf(*again, lifted, kept, resaved, error, true) && !holds(resaved, "PDFDeskMark"));

    auto secret = open(locked, "secret");
    check("saves edits into a protected file", secret && buildPdf(*secret, objects, assets, out, error));
    check("which stays protected", !Document::open(out, "", need, error) && need);
    auto reopened = open(out, "secret");
    check("and opens with the same password", reopened && has(*reopened, 0, L"Sample page 1"));
    check("everything lifts from a protected file", reopened && reopened->liftMarks(kept).size() == objects.size());

    check("merges", mergePdfs({ { &plain, "", 0 }, { &restricted, "", 90 }, { &locked, "secret", 0 } }, out, error));
    auto merged = open(out);
    check("merged page count", merged && merged->count() == 9);
    check("restricted file keeps its content", merged && has(*merged, 3, L"Sample page 1"));
    check("password file keeps its content", merged && has(*merged, 8, L"zebra"));
    check("rotation applied", merged && merged->size(3).w > merged->size(3).h && merged->size(0).w < merged->size(0).h);
    check("merge without the password fails loudly", !mergePdfs({ { &plain, "", 0 }, { &locked, "", 0 } }, out, error) && !error.empty());

    check("inserts into a document", insertPdfs({ &plain, "", 0 }, { { &restricted, "", 0 }, { &locked, "secret", 0 } }, 1, out, error));
    auto inserted = open(out);
    check("inserted at the chosen page", inserted && inserted->count() == 9 && has(*inserted, 0, L"Sample page 1")
          && has(*inserted, 1, L"Sample page 1") && has(*inserted, 7, L"Sample page 2"));
    auto moved = inserted ? inserted->outline() : std::vector<OutlineItem>();
    check("contents follow the moved page", moved.size() == 1 && moved[0].page == 7);
    check("inserts into a protected file", insertPdfs({ &locked, "secret", 0 }, { { &plain, "", 0 } }, 99, out, error));
    auto longer = open(out, "secret");
    check("at the end, still protected", longer && longer->count() == 6 && has(*longer, 3, L"Sample page 1") && !open(out));

    Writer w;
    writeObjects(w, objects);
    Reader r(w.data);
    check("edits survive a round trip", readObjects(r) == objects && r.ok);
    Bytes cut(w.data.begin(), w.data.begin() + w.data.size() / 2);
    Reader broken(cut);
    readObjects(broken);
    check("damaged edits are detected", !broken.ok);

    std::wstring file = L"native\\build\\safe-write.tmp-test";
    Bytes back;
    check("safe write", writeFileSafe(file, "first", 5) && writeFileSafe(file, "second", 6) && readFile(file, back) && back.size() == 6);
    HANDLE held = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    bool refused = !writeFileSafe(file, "third", 5);
    CloseHandle(held);
    check("a blocked write leaves the file intact", refused && readFile(file, back) && back.size() == 6);
    check("and no temporary files", listFiles(L"native\\build", L"safe-write.tmp-test.*.tmp").empty());
    DeleteFileW(file.c_str());

    // the data folder of the app's old name
    std::wstring before = L"native\\build\\old-name.tmp-test", now = L"native\\build\\new-name.tmp-test";
    CreateDirectoryW(before.c_str(), nullptr);
    writeFileSafe(before + L"\\kept.txt", "mine", 4);
    check("the old data folder is taken over", takeOverFolder(before, now) == now && readFile(now + L"\\kept.txt", back) && back.size() == 4
        && GetFileAttributesW(before.c_str()) == INVALID_FILE_ATTRIBUTES);
    CreateDirectoryW(before.c_str(), nullptr);
    check("an existing new folder is left as it is", takeOverFolder(before, now) == now && fileExists(now + L"\\kept.txt"));
    DeleteFileW((now + L"\\kept.txt").c_str());
    RemoveDirectoryW(now.c_str());
    RemoveDirectoryW(before.c_str());

    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
