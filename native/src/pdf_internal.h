// Shared by the parts that write PDFs (pdf.cpp, pdf_marks.cpp).
#pragma once
#include "pdf.h"

// matrix from "view space, y up" to PDF user space
struct Placement { double a, b, c, d, e, f; };
Placement placementOf(Document& d, int page);

// writes the whole document, keeping its protection
bool saveCopy(FPDF_DOCUMENT doc, Bytes& out);


bool addMarkAnnot(FPDF_PAGE page, const Placement& m, float pageHeight, const Obj& o);

// the page object drawing a freehand line or highlight; null when there is nothing to draw
FPDF_PAGEOBJECT drawingObject(const Placement& m, float pageHeight, const Obj& o);
// adds an addition as an annotation PDF Desk can lift back, drawn by "content" (which it takes over)
bool addEditable(FPDF_PAGE page, const Placement& m, float pageHeight, const Obj& o, const Asset* asset,
                 const std::vector<FPDF_PAGEOBJECT>& content);
