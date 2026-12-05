Target amd64-unicode
Unicode true
!include "MUI2.nsh"

!ifndef APP_VERSION
  !define APP_VERSION "2.0.0"
!endif

Name "Launchy"
OutFile "${OUT_FILE}"
InstallDir "$LOCALAPPDATA\Programs\Launchy"
InstallDirRegKey HKCU "Software\Launchy" "InstallDir"
RequestExecutionLevel user
SetCompressor /SOLID lzma

!define MUI_ABORTWARNING
!define MUI_ICON "${ICO_PATH}"
!define MUI_UNICON "${ICO_PATH}"
!define MUI_FINISHPAGE_RUN "$INSTDIR\launchy.exe"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

Section "Launchy (required)" SecCore
  SectionIn RO
  SetOutPath "$INSTDIR"

  IfFileExists "$INSTDIR\launchy.exe" 0 +3
    nsExec::ExecToLog '"$INSTDIR\launchy.exe" quit'
    Sleep 300

  File /r "${DIST_DIR}\*.*"

  WriteRegStr HKCU "Software\Launchy" "InstallDir" "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall.exe"

  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Launchy" "DisplayName" "Launchy"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Launchy" "DisplayVersion" "${APP_VERSION}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Launchy" "Publisher" "Launchy"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Launchy" "DisplayIcon" "$INSTDIR\launchy.exe,0"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Launchy" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Launchy" "NoModify" 1
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Launchy" "NoRepair" 1
SectionEnd

Section "Start on Windows login" SecAutostart
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "Launchy" '"$INSTDIR\launchy.exe" --hidden'
SectionEnd

Section "Start Menu shortcuts" SecStartMenu
  CreateDirectory "$SMPROGRAMS\Launchy"
  CreateShortcut "$SMPROGRAMS\Launchy\Launchy.lnk" "$INSTDIR\launchy.exe" "" "$INSTDIR\launchy.exe" 0
  CreateShortcut "$SMPROGRAMS\Launchy\Uninstall Launchy.lnk" "$INSTDIR\Uninstall.exe" "" "$INSTDIR\Uninstall.exe" 0
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecCore} "Launchy launcher binary and Qt runtime libraries."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecAutostart} "Automatically start Launchy quietly in the background on Windows login."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecStartMenu} "Create Launchy shortcuts in the Start Menu."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  IfFileExists "$INSTDIR\launchy.exe" 0 +3
    nsExec::ExecToLog '"$INSTDIR\launchy.exe" quit'
    Sleep 300

  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "Launchy"
  DeleteRegKey HKCU "Software\Launchy"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Launchy"

  Delete "$SMPROGRAMS\Launchy\Launchy.lnk"
  Delete "$SMPROGRAMS\Launchy\Uninstall Launchy.lnk"
  RMDir "$SMPROGRAMS\Launchy"

  RMDir /r "$INSTDIR\plugins"
  Delete "$INSTDIR\*.dll"
  Delete "$INSTDIR\launchy.exe"
  Delete "$INSTDIR\qt.conf"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
SectionEnd
