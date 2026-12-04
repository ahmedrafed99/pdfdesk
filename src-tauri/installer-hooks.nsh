; Lists PDF Tools Lite under "Open with" and in Default apps, without taking over .pdf by force.
; Per-user registry keys only; all removed on uninstall.

!define PROGID "PdfToolsLite.pdf"
!define APPEXE "pdf-tools-lite.exe"

!macro NSIS_HOOK_POSTINSTALL
  WriteRegStr HKCU "Software\Classes\${PROGID}" "" "PDF Document"
  WriteRegStr HKCU "Software\Classes\${PROGID}\DefaultIcon" "" "$INSTDIR\${APPEXE},0"
  WriteRegStr HKCU "Software\Classes\${PROGID}\shell\open\command" "" '"$INSTDIR\${APPEXE}" "%1"'
  WriteRegStr HKCU "Software\Classes\.pdf\OpenWithProgids" "${PROGID}" ""

  WriteRegStr HKCU "Software\Classes\Applications\${APPEXE}" "FriendlyAppName" "PDF Tools Lite"
  WriteRegStr HKCU "Software\Classes\Applications\${APPEXE}\SupportedTypes" ".pdf" ""
  WriteRegStr HKCU "Software\Classes\Applications\${APPEXE}\shell\open\command" "" '"$INSTDIR\${APPEXE}" "%1"'

  WriteRegStr HKCU "Software\PdfToolsLite\Capabilities" "ApplicationName" "PDF Tools Lite"
  WriteRegStr HKCU "Software\PdfToolsLite\Capabilities" "ApplicationDescription" "PDF reader, editor and merger"
  WriteRegStr HKCU "Software\PdfToolsLite\Capabilities\FileAssociations" ".pdf" "${PROGID}"
  WriteRegStr HKCU "Software\RegisteredApplications" "PDF Tools Lite" "Software\PdfToolsLite\Capabilities"

  ; tell Explorer that associations changed
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
!macroend

!macro NSIS_HOOK_POSTUNINSTALL
  DeleteRegKey HKCU "Software\Classes\${PROGID}"
  DeleteRegValue HKCU "Software\Classes\.pdf\OpenWithProgids" "${PROGID}"
  DeleteRegKey HKCU "Software\Classes\Applications\${APPEXE}"
  DeleteRegKey HKCU "Software\PdfToolsLite"
  DeleteRegValue HKCU "Software\RegisteredApplications" "PDF Tools Lite"
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
!macroend
