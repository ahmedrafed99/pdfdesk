; Per-user installer. Lists the app under "Open with" and in Default apps, without taking over .pdf by force.
; Built by tools/build-native.ps1 -Installer, which passes the names in src/name.h as /D defines.
Unicode true
SetCompressor /SOLID lzma
RequestExecutionLevel user

!define NAME "${APP_NAME}"
!define EXE "${APP_EXE}.exe"
!define PROGID "${APP_ID}.pdf"
!define UNINSTALL "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_ID}"
!define OLD_DIR "$LOCALAPPDATA\Programs\${OLD_APP_NAME}"

Name "${NAME}"
OutFile "build\${APP_SETUP}.exe"
InstallDir "$LOCALAPPDATA\Programs\${NAME}"
Icon "res\icon.ico"
UninstallIcon "res\icon.ico"
ShowInstDetails nevershow
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles

; files in use cannot be replaced or removed, so ask for the app to be closed first
!macro WaitUntilClosed CLASS TITLE
  ${Do}
    FindWindow $0 "${CLASS}"
    ${IfThen} $0 = 0 ${|} ${ExitDo} ${|}
    MessageBox MB_OKCANCEL|MB_ICONEXCLAMATION "Close ${TITLE}, then press OK to continue." /SD IDCANCEL IDOK +2
    Abort
  ${Loop}
!macroend
!include LogicLib.nsh

Section
  !insertmacro WaitUntilClosed "${APP_ID}Window" "${NAME}"
  !insertmacro WaitUntilClosed "${OLD_APP_ID}Window" "${OLD_APP_NAME}"

  SetOutPath "$INSTDIR"
  File "build\${EXE}"
  File "build\pdfium.dll"
  File /r "build\licenses"
  RMDir /r "$INSTDIR\typewriter"       ; pictures an earlier version kept here
  SetOutPath "$INSTDIR\typewriter"
  File "res\typewriter\paper.jpg"
  File /r "res\typewriter\sound"
  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateShortcut "$SMPROGRAMS\${NAME}.lnk" "$INSTDIR\${EXE}"

  WriteRegStr HKCU "Software\Classes\${PROGID}" "" "PDF Document"
  WriteRegStr HKCU "Software\Classes\${PROGID}\DefaultIcon" "" "$INSTDIR\${EXE},0"
  WriteRegStr HKCU "Software\Classes\${PROGID}\shell\open\command" "" '"$INSTDIR\${EXE}" "%1"'
  WriteRegStr HKCU "Software\Classes\.pdf\OpenWithProgids" "${PROGID}" ""
  WriteRegStr HKCU "Software\Classes\Applications\${EXE}" "FriendlyAppName" "${NAME}"
  WriteRegStr HKCU "Software\Classes\Applications\${EXE}\SupportedTypes" ".pdf" ""
  WriteRegStr HKCU "Software\Classes\Applications\${EXE}\shell\open\command" "" '"$INSTDIR\${EXE}" "%1"'
  WriteRegStr HKCU "Software\${APP_ID}\Capabilities" "ApplicationName" "${NAME}"
  WriteRegStr HKCU "Software\${APP_ID}\Capabilities" "ApplicationDescription" "PDF reader, editor and merger"
  WriteRegStr HKCU "Software\${APP_ID}\Capabilities\FileAssociations" ".pdf" "${PROGID}"
  WriteRegStr HKCU "Software\RegisteredApplications" "${NAME}" "Software\${APP_ID}\Capabilities"

  WriteRegStr HKCU "${UNINSTALL}" "DisplayName" "${NAME}"
  WriteRegStr HKCU "${UNINSTALL}" "DisplayVersion" "1.0.0"
  WriteRegStr HKCU "${UNINSTALL}" "DisplayIcon" "$INSTDIR\${EXE}"
  WriteRegStr HKCU "${UNINSTALL}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegDWORD HKCU "${UNINSTALL}" "NoModify" 1

  ; remove the app under its old name; its uninstaller leaves signatures and bookmarks alone
  ${If} ${FileExists} "${OLD_DIR}\uninstall.exe"
    ExecWait '"${OLD_DIR}\uninstall.exe" /S _?=${OLD_DIR}'
    Delete "${OLD_DIR}\uninstall.exe"    ; run in place, it cannot remove itself
    RMDir "${OLD_DIR}"
  ${EndIf}

  ; tell Explorer that associations changed
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd

; saved signatures and bookmarks in %LOCALAPPDATA%\${APP_ID} are left in place
Section "Uninstall"
  Delete "$INSTDIR\${EXE}"
  Delete "$INSTDIR\pdfium.dll"
  RMDir /r "$INSTDIR\licenses"
  RMDir /r "$INSTDIR\typewriter"
  RMDir /r "$LOCALAPPDATA\${APP_ID}\typewriter-classic-v1"      ; the download, not what was made
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\${NAME}.lnk"
  DeleteRegKey HKCU "Software\Classes\${PROGID}"
  DeleteRegValue HKCU "Software\Classes\.pdf\OpenWithProgids" "${PROGID}"
  DeleteRegKey HKCU "Software\Classes\Applications\${EXE}"
  DeleteRegKey HKCU "Software\${APP_ID}"
  DeleteRegValue HKCU "Software\RegisteredApplications" "${NAME}"
  DeleteRegKey HKCU "${UNINSTALL}"
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd
