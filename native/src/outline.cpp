#include "outline.h"

void OutlineTree::reset(std::vector<OutlineItem> list) {
    entries = std::move(list);
    open.assign(entries.size(), false);
    anyChildren = false;
    for (int i = 0; i < (int)entries.size() && !anyChildren; i++) anyChildren = hasChildren(i);
    refresh();
    while (shown.size() == 1 && hasChildren(shown[0]) && !open[shown[0]]) toggle(shown[0]);
}

bool OutlineTree::hasChildren(int i) const {
    return i + 1 < (int)entries.size() && entries[i + 1].depth > entries[i].depth;
}

void OutlineTree::toggle(int i) {
    if (i < 0 || i >= (int)entries.size() || !hasChildren(i)) return;
    open[i] = !open[i];
    refresh();
}

void OutlineTree::refresh() {
    shown.clear();
    int foldedAt = -1;                                         // depth of the folded entry being skipped
    for (int i = 0; i < (int)entries.size(); i++) {
        if (foldedAt >= 0 && entries[i].depth > foldedAt) continue;
        foldedAt = hasChildren(i) && !open[i] ? entries[i].depth : -1;
        shown.push_back(i);
    }
}
