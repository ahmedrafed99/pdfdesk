// The app's names, in one place: read by the C++ code, res/app.rc and, through tools/build-native.ps1, the installer.
// Keep every line a plain "#define KEY "value"", which is all the build script understands.
#pragma once

#define APP_NAME "PDF Desk"             // as people see it
#define APP_ID "PDFDesk"                // the data folder, registry keys and window classes
#define APP_EXE "pdfdesk"               // pdfdesk.exe
#define APP_SETUP "PDF-Desk-Setup"      // the installer
#define APP_DATA_VAR "PDFDESK_DATA"     // overrides the data folder, used by tests
#define APP_ADDON_VAR "PDFDESK_ADDON_URL"       // downloads the extra typewriter from elsewhere, used by tests

// what the app was called before: its data folder is taken over and the installer removes it
#define OLD_APP_NAME "PDF Tools Native"
#define OLD_APP_ID "PDFToolsNative"
