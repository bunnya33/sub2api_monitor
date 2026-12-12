Unicode true
!include "MUI2.nsh"
!include "x64.nsh"
Name "Sub2API Radar (Qt)"
OutFile "${OUTPUT}"
InstallDir "$LOCALAPPDATA\Programs\sub2api-radar-qt"
InstallDirRegKey HKCU "Software\Sub2API Radar Qt" "InstallDir"
RequestExecutionLevel user
SetCompressor /SOLID lzma
VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=1033 "ProductName" "Sub2API Radar (Qt)"
VIAddVersionKey /LANG=1033 "FileDescription" "Sub2API Radar Qt Setup"
VIAddVersionKey /LANG=1033 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "LegalCopyright" "Sub2API Radar contributors"
!define MUI_ICON "..\assets\app.ico"
!define MUI_UNICON "..\assets\app.ico"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\sub2api_radar_qt.exe"
!define MUI_FINISHPAGE_RUN_TEXT "运行 Sub2API Radar (Qt)"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "SimpChinese"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_OK "此安装包需要 64 位 Windows 10 或更高版本。"
    Abort
  ${EndIf}
FunctionEnd

Section "Sub2API Radar Qt" Main
  IfFileExists "$INSTDIR\sub2api_radar_qt.exe" 0 +3
    ExecWait '"$INSTDIR\sub2api_radar_qt.exe" --quit'
    Sleep 700
  SetOutPath "$INSTDIR"
  File /r "${BUNDLE}\*.*"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateShortcut "$SMPROGRAMS\Sub2API Radar (Qt).lnk" "$INSTDIR\sub2api_radar_qt.exe"
  CreateShortcut "$DESKTOP\Sub2API Radar (Qt).lnk" "$INSTDIR\sub2api_radar_qt.exe"
  WriteRegStr HKCU "Software\Sub2API Radar Qt" "InstallDir" "$INSTDIR"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sub2API Radar Qt" "DisplayName" "Sub2API Radar (Qt)"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sub2API Radar Qt" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sub2API Radar Qt" "DisplayIcon" "$INSTDIR\sub2api_radar_qt.exe"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sub2API Radar Qt" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sub2API Radar Qt" "NoModify" 1
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sub2API Radar Qt" "NoRepair" 1
SectionEnd

Section "Uninstall"
  ExecWait '"$INSTDIR\sub2api_radar_qt.exe" --quit'
  Sleep 700
  Delete "$SMPROGRAMS\Sub2API Radar (Qt).lnk"
  Delete "$DESKTOP\Sub2API Radar (Qt).lnk"
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "Sub2API Radar Qt"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sub2API Radar Qt"
  DeleteRegKey HKCU "Software\Sub2API Radar Qt"
  Delete "$INSTDIR\sub2api_radar_qt.exe"
  Delete "$INSTDIR\*.dll"
  RMDir /r "$INSTDIR\generic"
  RMDir /r "$INSTDIR\iconengines"
  RMDir /r "$INSTDIR\imageformats"
  RMDir /r "$INSTDIR\networkinformation"
  RMDir /r "$INSTDIR\platforms"
  RMDir /r "$INSTDIR\styles"
  RMDir /r "$INSTDIR\tls"
  RMDir /r "$INSTDIR\licenses"
  RMDir /r "$INSTDIR\docs"
  Delete "$INSTDIR\THIRD-PARTY-NOTICES.txt"
  Delete "$INSTDIR\README.txt"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  ; User configuration in APPDATA is deliberately retained.
SectionEnd
