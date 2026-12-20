// The table of contents as a tree that folds. It only needs each entry's depth, so it works for any PDF.
#pragma once
#include "pdf.h"

class OutlineTree {
public:
    // Everything starts folded, except a lone entry that wraps the whole document (often the book's title).
    void reset(std::vector<OutlineItem> list);
    const std::vector<OutlineItem>& items() const { return entries; }
    const std::vector<int>& rows() const { return shown; }     // the entries not hidden inside a folded one
    bool hasChildren(int i) const;
    bool isOpen(int i) const { return open[i]; }
    bool folds() const { return anyChildren; }                // false for a flat list
    void toggle(int i);

private:
    void refresh();
    std::vector<OutlineItem> entries;                          // in document order, parents before children
    std::vector<bool> open;
    std::vector<int> shown;
    bool anyChildren = false;
};
