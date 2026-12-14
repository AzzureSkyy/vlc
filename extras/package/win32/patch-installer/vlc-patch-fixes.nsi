; Installer of the fixed win64 plugins of this branch (see README-FIXES.md).
;
; It is not tied to one VLC release: it fixes any VLC 3.0.x (64-bit),
; installed or portable. The plugins it replaces are backed up first, and
; after installing, every fixed plugin is checked with vlc-cache-gen: one
; that does not load with that VLC (missing libvlccore function, other
; plugin ABI) is replaced by the backup again. The uninstaller puts the
; backed up plugins back, unless VLC was updated in the meantime.
;
; makensis -DPATCHED=<dir> -DPLUGINS_NSH=<file> -DBUILT_FOR=<version>
;          [-DBUILD=<n>] [-DOUTFILE=<exe>]
;   PATCHED:     CI artifact (plugins\..., README-FIXES.md, COMMITS,
;                SHA256SUMS)
;   PLUGINS_NSH: defines FOR_EACH_PLUGIN for the plugins of PATCHED
;   BUILT_FOR:   VLC version the plugins were built from
; build-installer.sh does all of this.

Unicode true
SetCompressor /SOLID lzma
RequestExecutionLevel admin

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "x64.nsh"
!include "FileFunc.nsh"

!ifndef PATCHED
  !error "PATCHED is not defined"
!endif
!ifndef PLUGINS_NSH
  !error "PLUGINS_NSH is not defined"
!endif
!ifndef BUILT_FOR
  !error "BUILT_FOR is not defined"
!endif
!ifndef BUILD
  !define BUILD 1
!endif
!ifndef OUTFILE
  !define OUTFILE "vlc-3.0-patch-fixes-win64.exe"
!endif
!ifndef BRANCH
  !define BRANCH "3.0.24-fixes"
!endif

; FOR_EACH_PLUGIN _MACRO: !insertmacro ${_MACRO} "<dir>" "<file>" for
; every plugins\<dir>\<file> of PATCHED
!include "${PLUGINS_NSH}"

!define PRODUCT     "VLC patch fixes"
!define PUBLISHER   "AzzureSkyy"
!define URL         "https://github.com/AzzureSkyy/vlc/blob/${BRANCH}/README-FIXES.md"
!define SOURCE_URL  "https://github.com/AzzureSkyy/vlc/tree/${BRANCH}"
!define ARP_KEY     "Software\Microsoft\Windows\CurrentVersion\Uninstall\VLC patch fixes"
!define PATCH_DIR   "patch-fixes"

Var VlcVersion

Name "${PRODUCT}"
Caption "${PRODUCT} (${BUILT_FOR}, build ${BUILD})"
OutFile "${OUTFILE}"
ShowInstDetails show
ShowUninstDetails show
BrandingText "${PUBLISHER}/vlc ${BRANCH}"

VIProductVersion "${BUILT_FOR}.${BUILD}"
VIAddVersionKey "ProductName"     "${PRODUCT}"
VIAddVersionKey "ProductVersion"  "${BUILT_FOR}-fixes.${BUILD}"
VIAddVersionKey "FileVersion"     "${BUILT_FOR}.${BUILD}"
VIAddVersionKey "FileDescription" "${PRODUCT} installer for VLC media player 3.0 (64-bit)"
VIAddVersionKey "CompanyName"     "${PUBLISHER}"
VIAddVersionKey "LegalCopyright"  "VideoLAN and contributors, GNU GPL v2 or later"

!define MUI_ICON   "${__FILEDIR__}\..\..\..\..\share\icons\vlc.ico"
!define MUI_UNICON "${__FILEDIR__}\..\..\..\..\share\icons\vlc.ico"
!define MUI_ABORTWARNING

!define MUI_WELCOMEPAGE_TITLE "${PRODUCT}"
!define MUI_WELCOMEPAGE_TEXT "This installs fixed plugins into VLC media player 3.0 (64-bit):$\r$\n$\r$\n\
  - Blu-ray / DVD: no more frozen or black picture after seeking$\r$\n\
  - Readable interface and playlist text on high DPI screens$\r$\n\
  - Playlist folders pick up the files added to them$\r$\n\
  - Devices > Discs plays DVDs and Blu-rays directly$\r$\n$\r$\n\
  They are built from VLC ${BUILT_FOR} and work with any VLC 3.0.x: each fix is checked after installing and left out if your VLC cannot load it. Your settings are not changed, and your plugins are kept to be put back if you uninstall the fixes.$\r$\n$\r$\n\
  Close VLC before continuing."
!insertmacro MUI_PAGE_WELCOME
!define MUI_LICENSEPAGE_TEXT_TOP "VLC and these plugins are free software. Source code: ${SOURCE_URL}"
!insertmacro MUI_PAGE_LICENSE "${__FILEDIR__}\..\..\..\..\COPYING"
!define MUI_DIRECTORYPAGE_TEXT_TOP "Folder of the VLC media player 3.0 (64-bit) to fix. The installed VLC is selected; choose another folder to fix a portable VLC."
!define MUI_DIRECTORYPAGE_TEXT_DESTINATION "VLC media player folder"
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE DirectoryLeave
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_LINK "What changed (README-FIXES.md)"
!define MUI_FINISHPAGE_LINK_LOCATION "${URL}"
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

; "major.minor.revision" of the libvlccore.dll of _VLCDIR, "" if unknown
!macro READ_VLC_VERSION _VLCDIR _OUT
  ClearErrors
  GetDLLVersion "${_VLCDIR}\libvlccore.dll" $1 $2
  ${If} ${Errors}
	StrCpy ${_OUT} ""
  ${Else}
	IntOp $3 $1 >> 16
	IntOp $3 $3 & 0xFFFF
	IntOp $4 $1 & 0xFFFF
	IntOp $5 $2 >> 16
	IntOp $5 $5 & 0xFFFF
	StrCpy ${_OUT} "$3.$4.$5"
  ${EndIf}
!macroend

; A running VLC keeps libvlccore.dll mapped, which cannot be opened for writing
!macro WAIT_FOR_VLC_EXIT _VLCDIR
  ${Do}
	ClearErrors
	FileOpen $9 "${_VLCDIR}\libvlccore.dll" a
	${IfNot} ${Errors}
	  FileClose $9
	  ${ExitDo}
	${EndIf}
	${IfCmd} MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION \
		"VLC media player is running.$\r$\n$\r$\nClose every VLC window, then click Retry." \
		/SD IDCANCEL IDCANCEL ${||} Abort "VLC media player is running." ${|}
  ${Loop}
!macroend

!macro UPDATE_CACHE _VLCDIR
  DetailPrint "Updating the plugin cache..."
  nsExec::ExecToLog '"${_VLCDIR}\vlc-cache-gen.exe" "${_VLCDIR}\plugins"'
  Pop $0
!macroend

; $R6: backup folder, $R7: state file
!macro INSTALL_PLUGIN _DIR _FILE
  ReadINIStr $0 "$R7" "added" "${_DIR}\${_FILE}"
  ${If} ${FileExists} "$R6\${_DIR}\${_FILE}"
  ${OrIf} $0 == 1
	; already done by an earlier install: what is there now is a fixed plugin
  ${ElseIf} ${FileExists} "$INSTDIR\plugins\${_DIR}\${_FILE}"
	CreateDirectory "$R6\${_DIR}"
	ClearErrors
	CopyFiles /SILENT "$INSTDIR\plugins\${_DIR}\${_FILE}" "$R6\${_DIR}\${_FILE}"
	${If} ${Errors}
	  Abort "Could not back up plugins\${_DIR}\${_FILE}"
	${EndIf}
	DetailPrint "Backed up plugins\${_DIR}\${_FILE}"
  ${Else}
	WriteINIStr "$R7" "added" "${_DIR}\${_FILE}" 1
  ${EndIf}
  SetOutPath "$INSTDIR\plugins\${_DIR}"
  File "${PATCHED}\plugins\${_DIR}\${_FILE}"
!macroend

; vlc-cache-gen only lists the plugins it could load.
; $R8: number of working plugins, $R9: list of the ones put back
!macro VERIFY_PLUGIN _DIR _FILE
  nsExec::Exec '"$SYSDIR\findstr.exe" /M /L /C:"${_FILE}" "$INSTDIR\plugins\plugins.dat"'
  Pop $0
  ${If} $0 == 0
	IntOp $R8 $R8 + 1
	DetailPrint "Checked plugins\${_DIR}\${_FILE}"
  ${Else}
	DetailPrint "plugins\${_DIR}\${_FILE} does not load with VLC $VlcVersion, putting yours back"
	StrCpy $R9 "$R9$\r$\n    ${_DIR}\${_FILE}"
	${If} ${FileExists} "$R6\${_DIR}\${_FILE}"
	  ClearErrors
	  CopyFiles /SILENT "$R6\${_DIR}\${_FILE}" "$INSTDIR\plugins\${_DIR}\${_FILE}"
	  ${IfNot} ${Errors}
		Delete "$R6\${_DIR}\${_FILE}"
	  ${EndIf}
	${Else}
	  Delete "$INSTDIR\plugins\${_DIR}\${_FILE}"
	  DeleteINIStr "$R7" "added" "${_DIR}\${_FILE}"
	${EndIf}
  ${EndIf}
!macroend

; $R0: VLC folder
!macro REMOVE_ADDED_PLUGIN _DIR _FILE
  ReadINIStr $0 "$INSTDIR\state.ini" "added" "${_DIR}\${_FILE}"
  ${If} $0 == 1
	Delete "$R0\plugins\${_DIR}\${_FILE}"
	DetailPrint "Removed plugins\${_DIR}\${_FILE}"
  ${EndIf}
!macroend

; Checks $INSTDIR, sets $VlcVersion. $0: error message, "" if fine
Function CheckVLC
  StrCpy $0 ""
  ${IfNot} ${FileExists} "$INSTDIR\vlc.exe"
  ${OrIfNot} ${FileExists} "$INSTDIR\libvlccore.dll"
  ${OrIfNot} ${FileExists} "$INSTDIR\plugins\*.*"
	StrCpy $0 "VLC media player was not found in$\r$\n$INSTDIR"
	Return
  ${EndIf}

  ; machine of the PE header
  ClearErrors
  FileOpen $1 "$INSTDIR\libvlccore.dll" r
  ${If} ${Errors}
	StrCpy $0 "Cannot read $INSTDIR\libvlccore.dll"
	Return
  ${EndIf}
  FileSeek $1 60 SET
  FileReadByte $1 $2
  FileReadByte $1 $3
  IntOp $3 $3 << 8
  IntOp $2 $2 | $3
  IntOp $2 $2 + 4
  FileSeek $1 $2 SET
  FileReadByte $1 $3
  FileReadByte $1 $4
  FileClose $1
  IntOp $4 $4 << 8
  IntOp $3 $3 | $4
  ${If} $3 <> 0x8664
	StrCpy $0 "The VLC media player in $INSTDIR is not the 64-bit version.$\r$\n$\r$\nThese fixes are for VLC 64-bit."
	Return
  ${EndIf}

  !insertmacro READ_VLC_VERSION "$INSTDIR" $VlcVersion
  ${If} $VlcVersion == ""
	StrCpy $0 "Cannot read the version of the VLC media player in $INSTDIR"
	Return
  ${EndIf}
  ${If} $3 <> 3
  ${OrIf} $4 <> 0
	StrCpy $0 "These fixes are for VLC media player 3.0.x, but $INSTDIR has VLC $VlcVersion, whose plugins are not compatible."
  ${EndIf}
FunctionEnd

Function .onInit
  ${IfNot} ${RunningX64}
	MessageBox MB_OK|MB_ICONSTOP "${PRODUCT} needs 64-bit Windows." /SD IDOK
	Abort
  ${EndIf}
  SetRegView 64
  ; /D=<folder> selects a portable VLC
  ${If} $INSTDIR == ""
	ReadRegStr $INSTDIR HKLM "Software\VideoLAN\VLC" "InstallDir"
	${If} $INSTDIR == ""
	  StrCpy $INSTDIR "$PROGRAMFILES64\VideoLAN\VLC"
	${EndIf}
  ${EndIf}
FunctionEnd

Function DirectoryLeave
  Call CheckVLC
  ${If} $0 != ""
	MessageBox MB_OK|MB_ICONSTOP "$0"
	Abort
  ${EndIf}
FunctionEnd

Section "Fixed plugins" SecPlugins
  SectionIn RO
  SetRegView 64
  Call CheckVLC
  ${If} $0 != ""
	MessageBox MB_OK|MB_ICONSTOP "$0" /SD IDOK
	Abort "$0"
  ${EndIf}
  DetailPrint "VLC media player $VlcVersion in $INSTDIR, fixes built from VLC ${BUILT_FOR}"
  !insertmacro WAIT_FOR_VLC_EXIT "$INSTDIR"

  StrCpy $R6 "$INSTDIR\${PATCH_DIR}\original"
  StrCpy $R7 "$INSTDIR\${PATCH_DIR}\state.ini"
  ReadINIStr $0 "$R7" "vlc" "version"
  ${If} $0 != $VlcVersion
	; VLC was reinstalled with another version since: its plugins are its own
	${If} $0 != ""
	  DetailPrint "VLC was changed from $0 to $VlcVersion: dropping the old backup"
	${EndIf}
	RMDir /r "$R6"
	DeleteINISec "$R7" "added"
  ${EndIf}
  CreateDirectory "$INSTDIR\${PATCH_DIR}"
  WriteINIStr "$R7" "vlc" "version" "$VlcVersion"
  WriteINIStr "$R7" "fixes" "built_for" "${BUILT_FOR}"
  WriteINIStr "$R7" "fixes" "build" "${BUILD}"
  WriteUninstaller "$INSTDIR\${PATCH_DIR}\uninstall.exe"

  !insertmacro FOR_EACH_PLUGIN INSTALL_PLUGIN

  SetOutPath "$INSTDIR\${PATCH_DIR}"
  File "${PATCHED}\README-FIXES.md"
  File "${PATCHED}\COMMITS"
  File "${PATCHED}\SHA256SUMS"

  ${If} ${FileExists} "$INSTDIR\vlc-cache-gen.exe"
	Delete "$INSTDIR\plugins\plugins.dat"
	!insertmacro UPDATE_CACHE "$INSTDIR"
	StrCpy $R8 0
	StrCpy $R9 ""
	!insertmacro FOR_EACH_PLUGIN VERIFY_PLUGIN
	${If} $R9 != ""
	  !insertmacro UPDATE_CACHE "$INSTDIR"
	  ${If} $R8 == 0
		SetOutPath "$INSTDIR"
		RMDir /r "$INSTDIR\${PATCH_DIR}"
		MessageBox MB_OK|MB_ICONSTOP "None of the fixes work with VLC $VlcVersion; it was left unchanged." /SD IDOK
		Abort "None of the fixes work with VLC $VlcVersion"
	  ${EndIf}
	  MessageBox MB_OK|MB_ICONEXCLAMATION "These fixes do not work with VLC $VlcVersion and were left out:$R9$\r$\n$\r$\nThe other fixes are installed." /SD IDOK
	${EndIf}
  ${Else}
	DetailPrint "vlc-cache-gen.exe not found: the plugins could not be checked"
  ${EndIf}

  ; Apps & features only lists the installed VLC; a portable one is
  ; uninstalled with its patch-fixes\uninstall.exe
  ReadRegStr $0 HKLM "Software\VideoLAN\VLC" "InstallDir"
  ${If} $0 == $INSTDIR
	WriteRegStr   HKLM "${ARP_KEY}" "DisplayName"          "${PRODUCT} for VLC media player"
	WriteRegStr   HKLM "${ARP_KEY}" "DisplayVersion"       "${BUILT_FOR}-fixes.${BUILD}"
	WriteRegStr   HKLM "${ARP_KEY}" "Publisher"            "${PUBLISHER}"
	WriteRegStr   HKLM "${ARP_KEY}" "DisplayIcon"          "$INSTDIR\vlc.exe"
	WriteRegStr   HKLM "${ARP_KEY}" "InstallLocation"      "$INSTDIR\${PATCH_DIR}"
	WriteRegStr   HKLM "${ARP_KEY}" "URLInfoAbout"         "${URL}"
	WriteRegStr   HKLM "${ARP_KEY}" "UninstallString"      '"$INSTDIR\${PATCH_DIR}\uninstall.exe"'
	WriteRegStr   HKLM "${ARP_KEY}" "QuietUninstallString" '"$INSTDIR\${PATCH_DIR}\uninstall.exe" /S'
	WriteRegDWORD HKLM "${ARP_KEY}" "NoModify" 1
	WriteRegDWORD HKLM "${ARP_KEY}" "NoRepair" 1
	${GetSize} "$INSTDIR\${PATCH_DIR}" "/S=0K" $0 $1 $2
	WriteRegDWORD HKLM "${ARP_KEY}" "EstimatedSize" $0
  ${Else}
	DetailPrint "To uninstall: $INSTDIR\${PATCH_DIR}\uninstall.exe"
  ${EndIf}
SectionEnd

Section "Uninstall"
  SetRegView 64
  ; $INSTDIR is the folder of the uninstaller: <VLC>\patch-fixes
  ${GetParent} "$INSTDIR" $R0
  ${IfNot} ${FileExists} "$INSTDIR\state.ini"
  ${OrIfNot} ${FileExists} "$R0\libvlccore.dll"
	MessageBox MB_OK|MB_ICONSTOP "VLC media player was not found in $R0." /SD IDOK
	Abort
  ${EndIf}
  !insertmacro WAIT_FOR_VLC_EXIT "$R0"

  !insertmacro READ_VLC_VERSION "$R0" $R2
  ReadINIStr $R3 "$INSTDIR\state.ini" "vlc" "version"
  ${If} $R2 != $R3
	DetailPrint "VLC was changed from $R3 to $R2 since the fixes were installed: its plugins are already its own"
  ${Else}
	${If} ${FileExists} "$INSTDIR\original\*.*"
	  ClearErrors
	  CopyFiles /SILENT "$INSTDIR\original\*.*" "$R0\plugins"
	  ${If} ${Errors}
		MessageBox MB_OK|MB_ICONSTOP "Some plugins could not be put back; they are kept in $INSTDIR\original." /SD IDOK
		Abort
	  ${EndIf}
	  DetailPrint "Put back the plugins of VLC $R2"
	${EndIf}
	!insertmacro FOR_EACH_PLUGIN REMOVE_ADDED_PLUGIN
	${If} ${FileExists} "$R0\vlc-cache-gen.exe"
	  !insertmacro UPDATE_CACHE "$R0"
	${EndIf}
  ${EndIf}

  ReadRegStr $0 HKLM "${ARP_KEY}" "InstallLocation"
  ${If} $0 == $INSTDIR
	DeleteRegKey HKLM "${ARP_KEY}"
  ${EndIf}
  RMDir /r "$INSTDIR\original"
  Delete "$INSTDIR\state.ini"
  Delete "$INSTDIR\README-FIXES.md"
  Delete "$INSTDIR\COMMITS"
  Delete "$INSTDIR\SHA256SUMS"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
SectionEnd
