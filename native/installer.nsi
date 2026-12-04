; Per-user installer. Lists PDF Tools Native under "Open with" and in Default apps, without taking over .pdf by force.
; Built by tools/build-native.ps1 -Installer
Unicode true
SetCompressor /SOLID lzma
RequestExecutionLevel user

!define NAME "PDF Tools Native"
!define EXE "pdftools.exe"
!define PROGID "PdfToolsNative.pdf"
!define UNINSTALL "Software\Microsoft\Windows\CurrentVersion\Uninstall\PdfToolsNative"

Name "${NAME}"
OutFile "build\PDF-Tools-Native-Setup.exe"
InstallDir "$LOCALAPPDATA\Programs\PDF Tools Native"
Icon "res\icon.ico"
UninstallIcon "res\icon.ico"
ShowInstDetails nevershow
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles

Section
  SetOutPath "$INSTDIR"
  File "build\${EXE}"
  File "build\pdfium.dll"
  File /r "build\licenses"
  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateShortcut "$SMPROGRAMS\${NAME}.lnk" "$INSTDIR\${EXE}"

  WriteRegStr HKCU "Software\Classes\${PROGID}" "" "PDF Document"
  WriteRegStr HKCU "Software\Classes\${PROGID}\DefaultIcon" "" "$INSTDIR\${EXE},0"
  WriteRegStr HKCU "Software\Classes\${PROGID}\shell\open\command" "" '"$INSTDIR\${EXE}" "%1"'
  WriteRegStr HKCU "Software\Classes\.pdf\OpenWithProgids" "${PROGID}" ""
  WriteRegStr HKCU "Software\Classes\Applications\${EXE}" "FriendlyAppName" "${NAME}"
  WriteRegStr HKCU "Software\Classes\Applications\${EXE}\SupportedTypes" ".pdf" ""
  WriteRegStr HKCU "Software\Classes\Applications\${EXE}\shell\open\command" "" '"$INSTDIR\${EXE}" "%1"'
  WriteRegStr HKCU "Software\PdfToolsNative\Capabilities" "ApplicationName" "${NAME}"
  WriteRegStr HKCU "Software\PdfToolsNative\Capabilities" "ApplicationDescription" "PDF reader, editor and merger"
  WriteRegStr HKCU "Software\PdfToolsNative\Capabilities\FileAssociations" ".pdf" "${PROGID}"
  WriteRegStr HKCU "Software\RegisteredApplications" "${NAME}" "Software\PdfToolsNative\Capabilities"

  WriteRegStr HKCU "${UNINSTALL}" "DisplayName" "${NAME}"
  WriteRegStr HKCU "${UNINSTALL}" "DisplayVersion" "1.0.0"
  WriteRegStr HKCU "${UNINSTALL}" "DisplayIcon" "$INSTDIR\${EXE}"
  WriteRegStr HKCU "${UNINSTALL}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegDWORD HKCU "${UNINSTALL}" "NoModify" 1
  ; tell Explorer that associations changed
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd

; saved signatures and bookmarks in %LOCALAPPDATA%\PDFToolsNative are left in place
Section "Uninstall"
  Delete "$INSTDIR\${EXE}"
  Delete "$INSTDIR\pdfium.dll"
  RMDir /r "$INSTDIR\licenses"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\${NAME}.lnk"
  DeleteRegKey HKCU "Software\Classes\${PROGID}"
  DeleteRegValue HKCU "Software\Classes\.pdf\OpenWithProgids" "${PROGID}"
  DeleteRegKey HKCU "Software\Classes\Applications\${EXE}"
  DeleteRegKey HKCU "Software\PdfToolsNative"
  DeleteRegValue HKCU "Software\RegisteredApplications" "${NAME}"
  DeleteRegKey HKCU "${UNINSTALL}"
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd
