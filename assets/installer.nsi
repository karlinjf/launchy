Target amd64-unicode
Unicode true
!include "MUI2.nsh"
!include "LogicLib.nsh"

!ifndef APP_VERSION
  !define APP_VERSION "3.0.11"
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
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE OnDirectoryLeave
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

Function .onVerifyInstDir
  StrLen $0 $INSTDIR
  ${If} $0 <= 3
    Abort
  ${EndIf}
FunctionEnd

Function OnDirectoryLeave
  StrCpy $0 $INSTDIR "" -1
  ${If} $0 == "\"
    StrCpy $INSTDIR $INSTDIR -1
  ${EndIf}
  StrCpy $0 $INSTDIR "" -7
  ${If} $0 != "\Launchy"
    StrCpy $INSTDIR "$INSTDIR\Launchy"
  ${EndIf}
FunctionEnd

!macro StopRunningLaunchy
  ${If} ${FileExists} "$INSTDIR\launchy.exe"
    nsExec::ExecToLog '"$INSTDIR\launchy.exe" quit'
    Pop $0
    StrCpy $1 0
    ${DoWhile} $1 < 10
      ClearErrors
      FileOpen $0 "$INSTDIR\launchy.exe" a
      ${IfNot} ${Errors}
        FileClose $0
        ${Break}
      ${EndIf}
      Sleep 150
      IntOp $1 $1 + 1
    ${Loop}
  ${EndIf}
!macroend

Section "Launchy (required)" SecCore
  SectionIn RO
  SetOutPath "$INSTDIR"

  !insertmacro StopRunningLaunchy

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
  !insertmacro StopRunningLaunchy

  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "Launchy"
  DeleteRegKey HKCU "Software\Launchy"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Launchy"

  Delete "$SMPROGRAMS\Launchy\Launchy.lnk"
  Delete "$SMPROGRAMS\Launchy\Uninstall Launchy.lnk"
  RMDir "$SMPROGRAMS\Launchy"

  StrLen $0 $INSTDIR
  ${If} $0 > 3
!ifdef UNINSTALL_LIST
  !include "${UNINSTALL_LIST}"
!else
  Delete "$INSTDIR\launchy.exe"
  Delete "$INSTDIR\qt.conf"
  RMDir "$INSTDIR\plugins\platforms"
  RMDir "$INSTDIR\plugins\styles"
  RMDir "$INSTDIR\plugins\sqldrivers"
  RMDir "$INSTDIR\plugins\imageformats"
  RMDir "$INSTDIR\plugins\iconengines"
  RMDir "$INSTDIR\plugins"
!endif
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  ${EndIf}
SectionEnd
