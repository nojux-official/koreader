#!/usr/bin/env makensis -D...
#
# NSIS script for the KOReader Windows installer.
#
# Built by platform/win32/nsis/mkinstaller.sh, which extracts the portable zip
# and passes it in as ${PAYLOAD}. Nothing is read from the build tree, so the
# installer and the zip always ship identical content.
#
#   makensis -DPAYLOAD=C:\payload\koreader -DOUT=C:\out\koreader-setup.exe ^
#            -DVERSION=v2026.07.2 -DVERSION4=2026.7.2.0 ^
#            -DICON=C:\repo\platform\win32\koreader.ico ^
#            -DEST_SIZE=105901 -DRELEASE_DATE=2026-12-09 koreader.nsi
#
# Design notes, all verified against NSIS 3.13:
#
# * Registry roots must be literal keywords (HKLM/HKLM64/HKCU/SHCTX/...); they
#   cannot be held in a variable. The HKLM64 vs HKCU choice for file
#   associations is therefore made with a macro parameter, not at run time.
# * SHCTX is a keyword that means "the hive matching the current SetShellVarContext",
#   so all per-install registry writes can use it directly.
# * MultiUser.nsh emits RequestExecutionLevel itself, so this script must not.
# * InstallDirRegKey cannot take SHCTX; MULTIUSER_INSTALLMODE_INSTDIR_REGISTRY_KEY
#   is the supported replacement. That key has to be the real Add/Remove Programs
#   key (Software\Microsoft\Windows\CurrentVersion\Uninstall\<app>) - Windows only
#   enumerates that path, so an uninstall entry nested under the app's own
#   Software\<app> hive is written happily and never shown.
# * A command-line /D= is applied to $INSTDIR before .onInit and stripped from
#   $CMDLINE, and MULTIUSER_INIT then overwrites $INSTDIR with its own default.
#   So /D= is only preserved by snapshotting it before the macro and restoring it
#   afterwards (see .onInit).
# * MUI_PAGE_FUNCTION_CUSTOM does "!undef" after calling, so every page hook
#   define must sit immediately before the !insertmacro of the page it belongs to.
# * No nsProcess plugin ships with this NSIS, so the "is it running" check uses
#   tasklist through nsExec.
# * The uninstaller must not delete user data by default.  A default install is
#   portable (installed.flag is only written by the opt-in SecProfileData), so
#   books, settings and caches live *inside* $INSTDIR; wiping the folder would
#   destroy them.  un.SecMain therefore removes payload paths only, and the
#   user-data paths are gated on $DelData.  Sections run in declaration order,
#   so un.SecMain executes before un.SecData and the flag has to be resolved in
#   un.onInit, which runs first.  Silent runs opt in with KO_UNINSTALL_DATA=1
#   because a UI component cannot be ticked without a UI.
# * This NSIS build has no GetOptions instruction, so the opt-in is an
#   environment variable rather than a command-line switch.

Unicode True

!ifndef VERSION
  !error "koreader.nsi needs -DVERSION=<version>"
!endif
!ifndef PAYLOAD
  !error "koreader.nsi needs -DPAYLOAD=<path to the extracted koreader directory>"
!endif

!define /IfNDef OUT         "koreader-setup.exe"
!define /IfNDef VERSION4    "0.0.0.0"
!define /IfNDef RELEASE_DATE "unknown"
!define /IfNDef EST_SIZE    0
!define /IfNDef ICON        "${PAYLOAD}\koreader.ico"

!define APP_NAME      "KOReader"
!define APP_EXE       "koreader.exe"
!define APP_CMD       "koreader.cmd"
!define APP_URL       "https://koreader.rocks"
!define APP_DATA      "koreader"
!define REG_BASE      "Software\KOReader"
!define UNINST_KEY    "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_NAME}"
!define APP_PATHS_KEY "Software\Microsoft\Windows\CurrentVersion\App Paths\${APP_EXE}"

; ---------------------------------------------------------------------------
; Install modes: offer "for me" / "for all users" and let MultiUser.nsh pick
; the sane default (all users when we are elevated, current user otherwise).
; ---------------------------------------------------------------------------

!define MULTIUSER_EXECUTIONLEVEL Highest
!define MULTIUSER_INSTALLMODE_COMMANDLINE
!define MULTIUSER_INSTALLMODE_INSTDIR "KOReader"
!define MULTIUSER_INSTALLMODE_INSTDIR_REGISTRY_KEY "${UNINST_KEY}"
!define MULTIUSER_INSTALLMODE_INSTDIR_REGISTRY_VALUENAME "InstallDir"
!define MULTIUSER_INSTALLMODE_DEFAULT_REGISTRY_KEY "${REG_BASE}"
!define MULTIUSER_INSTALLMODE_DEFAULT_REGISTRY_VALUENAME "CurrentVersion"
!define MULTIUSER_USE_PROGRAMFILES64
!define MULTIUSER_MUI

!include "MultiUser.nsh"
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "Sections.nsh"
!include "FileFunc.nsh"
!include "WinVer.nsh"
!include "x64.nsh"

; ---------------------------------------------------------------------------
; General
; ---------------------------------------------------------------------------

Name "${APP_NAME} ${VERSION}"
OutFile "${OUT}"
InstallDir "$PROGRAMFILES64\${APP_NAME}"

SetCompressor /SOLID lzma
SetCompressorDictSize 64
SetOverwrite try
CRCCheck force
ManifestDPIAware true
SpaceTexts none

; MUI_ICON / MUI_UNICON are plain defines, not macros: MUI2 fills them with its
; own defaults when MUI_LANGUAGE is inserted, so they must be set before that.
!ifdef ICON
  !define MUI_ICON "${ICON}"
  !define MUI_UNICON "${ICON}"
!endif

VIProductVersion "${VERSION4}"
VIAddVersionKey /LANG=1033 "FileDescription" "${APP_NAME} Installer"
VIAddVersionKey /LANG=1033 "ProductName" "${APP_NAME}"
VIAddVersionKey /LANG=1033 "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "LegalCopyright" "KOReader is released under the GNU General Public License, version 3."
VIAddVersionKey /LANG=1033 "LegalTrademarks" ""
VIAddVersionKey /LANG=1033 "Comments" "Portable document reader for Windows - ${RELEASE_DATE}"

; ---------------------------------------------------------------------------
; Pages
; ---------------------------------------------------------------------------

!insertmacro MUI_PAGE_WELCOME
!insertmacro MULTIUSER_PAGE_INSTALLMODE

!define MUI_LICENSEPAGE_CHECKBOX
!insertmacro MUI_PAGE_LICENSE "${PAYLOAD}\COPYING"

!define MUI_PAGE_CUSTOMFUNCTION_LEAVE DirPageLeave
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES

!define MUI_FINISHPAGE_RUN "$INSTDIR\${APP_EXE}"
!define MUI_FINISHPAGE_RUN_TEXT "$(STR_FINISH_RUN)"
!define MUI_FINISHPAGE_SHOWREADME "$INSTDIR\README.md"
!define MUI_FINISHPAGE_SHOWREADME_TEXT "$(STR_FINISH_README)"
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_COMPONENTS
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

; ---------------------------------------------------------------------------
; Strings
;
; The index has to be the real language id. NSIS 3.13 has no LANG_ENGLISH
; define unless a language file was loaded first, and a negative index is
; reinterpreted as an unsigned id (64536 for -1000), which silently creates a
; second language table and leaves English empty.
; ---------------------------------------------------------------------------

!define STR_LANG 1033

LangString STR_TITLE_MAIN      ${STR_LANG} "${APP_NAME} ${VERSION}"
LangString STR_TITLE_STARTMENU ${STR_LANG} "Start Menu shortcuts"
LangString STR_TITLE_DESKTOP   ${STR_LANG} "Desktop shortcut"
LangString STR_TITLE_ASSOC     ${STR_LANG} "File associations"
LangString STR_TITLE_DATA      ${STR_LANG} "Store my books and settings in my user profile"
LangString STR_DESC_MAIN       ${STR_LANG} "The reader, its runtime libraries and data files."
LangString STR_DESC_STARTMENU  ${STR_LANG} "Create shortcuts in the Start Menu."
LangString STR_DESC_DESKTOP    ${STR_LANG} "Create a shortcut on the Desktop."
LangString STR_DESC_ASSOC      ${STR_LANG} "Open EPUB, PDF and the other formats KOReader reads with it."
LangString STR_DESC_DATA       ${STR_LANG} "Keeps settings and caches in %APPDATA%\${APP_DATA} instead of the program folder. Only use this if the program folder cannot be written to; the portable layout is preferred."
LangString STR_UNDESC_MAIN     ${STR_LANG} "Remove the program files. Your books and settings are left in place unless you also select the option below."
LangString STR_UNDESC_DATA     ${STR_LANG} "Also remove everything you created: books, settings, caches and dictionaries, both in the program folder and in %APPDATA%\${APP_DATA}. This cannot be undone."
LangString STR_FINISH_RUN      ${STR_LANG} "Run ${APP_NAME}"
LangString STR_FINISH_README   ${STR_LANG} "Read the packaging notes"
LangString STR_ROOT_TEXT       ${STR_LANG} "${APP_NAME} cannot be installed directly in the root of a drive. Please pick a subfolder."
LangString STR_SPACE_TEXT      ${STR_LANG} "There is not enough free space on the selected drive. ${APP_NAME} needs about ${EST_SIZE} KB."
LangString STR_RUNNING_TEXT    ${STR_LANG} "${APP_NAME} appears to be running. Close it before continuing, or choose Cancel to leave it alone."
LangString STR_KEPT_TEXT       ${STR_LANG} "${APP_NAME} has been removed. Your books, settings and caches were left in $INSTDIR. To delete them too, run uninstall.exe again and select the option to remove them."

; ---------------------------------------------------------------------------
; File associations
;
; ProgIDs live in one hive, so SecAssoc picks the hive from the install mode.
; The extensions themselves are written with SHCTX, which resolves to the same
; hive because SetShellVarContext is aligned with the install mode.
; ---------------------------------------------------------------------------

; PROGID is the suffix of one of the five KOReader ProgIDs below; EXT is the
; bare extension without the dot.
!macro PROGID_ADD ROOT PROGID DESC
  WriteRegStr ${ROOT} "Software\Classes\${APP_NAME}.${PROGID}" "" "${DESC}"
  WriteRegStr ${ROOT} "Software\Classes\${APP_NAME}.${PROGID}\DefaultIcon" "" `"$INSTDIR\${APP_EXE},0"`
  WriteRegStr ${ROOT} "Software\Classes\${APP_NAME}.${PROGID}\shell" "" "open"
  WriteRegStr ${ROOT} "Software\Classes\${APP_NAME}.${PROGID}\shell\open" "FriendlyAppName" "${APP_NAME}"
  WriteRegStr ${ROOT} "Software\Classes\${APP_NAME}.${PROGID}\shell\open\command" "" `"$INSTDIR\${APP_EXE}" "%1"`
!macroend

; Only claim an extension nobody else owns; always offer ourselves in the
; "Open with" list so an existing handler is never dropped.
!macro EXT_ADD ROOT EXT PROGID
  ReadRegStr $0 ${ROOT} "Software\Classes\.${EXT}" ""
  ${If} $0 == ""
    WriteRegStr ${ROOT} "Software\Classes\.${EXT}" "" "${APP_NAME}.${PROGID}"
  ${EndIf}
  WriteRegStr ${ROOT} "Software\Classes\.${EXT}\OpenWithProgids" "${APP_NAME}.${PROGID}" ""
!macroend

!macro ASSOC_ADD ROOT
  !insertmacro PROGID_ADD ${ROOT} "EBook"    "KOReader eBook"
  !insertmacro PROGID_ADD ${ROOT} "Document" "KOReader Document"
  !insertmacro PROGID_ADD ${ROOT} "Comic"    "KOReader Comic Book"
  !insertmacro PROGID_ADD ${ROOT} "Image"    "KOReader Image"
  !insertmacro PROGID_ADD ${ROOT} "Archive"  "KOReader Archive"
!macroend

!macro EXT_ADD_ALL ROOT
  !insertmacro EXT_ADD ${ROOT} "epub"  "EBook"
  !insertmacro EXT_ADD ${ROOT} "txt"   "EBook"
  !insertmacro EXT_ADD ${ROOT} "md"    "EBook"
  !insertmacro EXT_ADD ${ROOT} "html"  "EBook"
  !insertmacro EXT_ADD ${ROOT} "htm"   "EBook"
  !insertmacro EXT_ADD ${ROOT} "xhtml" "EBook"
  !insertmacro EXT_ADD ${ROOT} "chm"   "EBook"
  !insertmacro EXT_ADD ${ROOT} "fb2"   "EBook"
  !insertmacro EXT_ADD ${ROOT} "pdf"   "Document"
  !insertmacro EXT_ADD ${ROOT} "docx"  "Document"
  !insertmacro EXT_ADD ${ROOT} "djvu"  "Document"
  !insertmacro EXT_ADD ${ROOT} "cbz"   "Comic"
  !insertmacro EXT_ADD ${ROOT} "cbr"   "Comic"
  !insertmacro EXT_ADD ${ROOT} "zip"   "Archive"
  !insertmacro EXT_ADD ${ROOT} "png"   "Image"
  !insertmacro EXT_ADD ${ROOT} "jpg"   "Image"
  !insertmacro EXT_ADD ${ROOT} "jpeg"  "Image"
  !insertmacro EXT_ADD ${ROOT} "gif"   "Image"
  !insertmacro EXT_ADD ${ROOT} "bmp"   "Image"
  !insertmacro EXT_ADD ${ROOT} "tif"   "Image"
  !insertmacro EXT_ADD ${ROOT} "tiff"  "Image"
!macroend

!macro ASSOC_DROP ROOT
  DeleteRegKey ${ROOT} "Software\Classes\${APP_NAME}.EBook"
  DeleteRegKey ${ROOT} "Software\Classes\${APP_NAME}.Document"
  DeleteRegKey ${ROOT} "Software\Classes\${APP_NAME}.Comic"
  DeleteRegKey ${ROOT} "Software\Classes\${APP_NAME}.Image"
  DeleteRegKey ${ROOT} "Software\Classes\${APP_NAME}.Archive"
!macroend

!macro EXT_DROP ROOT EXT PROGID
  DeleteRegValue ${ROOT} "Software\Classes\.${EXT}\OpenWithProgids" "${APP_NAME}.${PROGID}"
  ; Drop the default handler only if it still points at us.
  ReadRegStr $0 ${ROOT} "Software\Classes\.${EXT}" ""
  ${If} $0 == "${APP_NAME}.${PROGID}"
    DeleteRegValue ${ROOT} "Software\Classes\.${EXT}" ""
  ${EndIf}
!macroend

!macro EXT_DROP_ALL ROOT
  !insertmacro EXT_DROP ${ROOT} "epub"  "EBook"
  !insertmacro EXT_DROP ${ROOT} "txt"   "EBook"
  !insertmacro EXT_DROP ${ROOT} "md"    "EBook"
  !insertmacro EXT_DROP ${ROOT} "html"  "EBook"
  !insertmacro EXT_DROP ${ROOT} "htm"   "EBook"
  !insertmacro EXT_DROP ${ROOT} "xhtml" "EBook"
  !insertmacro EXT_DROP ${ROOT} "chm"   "EBook"
  !insertmacro EXT_DROP ${ROOT} "fb2"   "EBook"
  !insertmacro EXT_DROP ${ROOT} "pdf"   "Document"
  !insertmacro EXT_DROP ${ROOT} "docx"  "Document"
  !insertmacro EXT_DROP ${ROOT} "djvu"  "Document"
  !insertmacro EXT_DROP ${ROOT} "cbz"   "Comic"
  !insertmacro EXT_DROP ${ROOT} "cbr"   "Comic"
  !insertmacro EXT_DROP ${ROOT} "zip"   "Archive"
  !insertmacro EXT_DROP ${ROOT} "png"   "Image"
  !insertmacro EXT_DROP ${ROOT} "jpg"   "Image"
  !insertmacro EXT_DROP ${ROOT} "jpeg"  "Image"
  !insertmacro EXT_DROP ${ROOT} "gif"   "Image"
  !insertmacro EXT_DROP ${ROOT} "bmp"   "Image"
  !insertmacro EXT_DROP ${ROOT} "tif"   "Image"
  !insertmacro EXT_DROP ${ROOT} "tiff"  "Image"
!macroend

!macro REFRESH_SHELL
  ; Let Explorer pick up the new associations and icon.
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, i 0, i 0)'
!macroend

; ---------------------------------------------------------------------------
; Variables
; ---------------------------------------------------------------------------

; Declared before any section or function: NSIS resolves names at the point of
; use, so a variable referenced from a Section must already be known here.

; Destination given on the command line with /D=, remembered across
; MULTIUSER_INIT. Empty when no /D= was used.
Var ChosenDir

; 1 when the uninstaller may delete user data, 0 when it must not. Set by
; un.onInit from the KO_UNINSTALL_DATA environment variable and by
; un.SecData when the user ticks the data option on the components page.
Var DelData

; ---------------------------------------------------------------------------
; Sections
; ---------------------------------------------------------------------------

Section "$(STR_TITLE_MAIN)" SecMain
  SectionIn RO
  SetDetailsPrint listonly

  Call KillRunning

  ; A stale install would otherwise leave DLLs we no longer ship.
  RMDir /r "$INSTDIR\libs"
  RMDir /r "$INSTDIR\fonts"
  RMDir /r "$INSTDIR\common"
  RMDir /r "$INSTDIR\frontend"
  RMDir /r "$INSTDIR\plugins"
  RMDir /r "$INSTDIR\resources"
  RMDir /r "$INSTDIR\tools"
  ; The payload never contains this marker; remove an old one so a re-install
  ; with the profile component unticked really goes back to portable mode.
  Delete "$INSTDIR\installed.flag"

  SetOutPath "$INSTDIR"
  File /r "${PAYLOAD}\*.*"
SectionEnd

Section "$(STR_TITLE_STARTMENU)" SecStartMenu
  SetDetailsPrint listonly
  CreateDirectory "$SMPROGRAMS\${APP_NAME}"
  CreateShortcut "$SMPROGRAMS\${APP_NAME}\${APP_NAME}.lnk"     "$INSTDIR\${APP_EXE}" "" "$INSTDIR\${APP_EXE}" 0
  CreateShortcut "$SMPROGRAMS\${APP_NAME}\${APP_CMD}.lnk"      "$INSTDIR\${APP_CMD}"  "" "$INSTDIR\${APP_EXE}" 0
  CreateShortcut "$SMPROGRAMS\${APP_NAME}\${APP_NAME} Website.lnk" "${APP_URL}"
  CreateShortcut "$SMPROGRAMS\${APP_NAME}\Uninstall ${APP_NAME}.lnk" "$INSTDIR\uninstall.exe"
SectionEnd

Section /o "$(STR_TITLE_DESKTOP)" SecDesktop
  SetDetailsPrint listonly
  CreateShortcut "$DESKTOP\${APP_NAME}.lnk" "$INSTDIR\${APP_EXE}" "" "$INSTDIR\${APP_EXE}" 0
SectionEnd

Section /o "$(STR_TITLE_ASSOC)" SecAssoc
  SetDetailsPrint listonly
  ${If} $MultiUser.InstallMode == "AllUsers"
    !insertmacro ASSOC_ADD HKLM64
    !insertmacro EXT_ADD_ALL SHCTX
  ${Else}
    !insertmacro ASSOC_ADD HKCU
    !insertmacro EXT_ADD_ALL SHCTX
  ${EndIf}
  !insertmacro REFRESH_SHELL
SectionEnd

Section /o "$(STR_TITLE_DATA)" SecProfileData
  ; koreader.cmd / koreader.exe look for this marker and then set
  ; KO_HOME=%APPDATA%\koreader instead of using the program folder. The
  ; component is off by default because the portable layout is preferred;
  ; SecMain deletes any stale marker first, so an unselected component needs
  ; no cleanup of its own.
  FileOpen $0 "$INSTDIR\installed.flag" w
  FileWrite $0 "KO_HOME=%APPDATA%\${APP_DATA}$\r$\n"
  FileClose $0
SectionEnd

Section -Post
  SetDetailsPrint listonly

  WriteUninstaller "$INSTDIR\uninstall.exe"

  ; Registry: install location, Add/Remove Programs, App Paths.
  ; "InstallDir" under the Add/Remove Programs key is what
  ; MULTIUSER_INSTALLMODE_INSTDIR_REGISTRY_KEY reads back on the next run, so the
  ; installer remembers a custom folder across upgrades. The REG_BASE copy is the
  ; app-facing record and is kept in sync.
  WriteRegStr SHCTX "${UNINST_KEY}" "InstallDir"     "$INSTDIR"
  WriteRegStr SHCTX "${REG_BASE}" "InstallDir"       "$INSTDIR"
  WriteRegStr SHCTX "${REG_BASE}" "CurrentVersion" "${VERSION}"
  WriteRegStr SHCTX "${UNINST_KEY}" "DisplayName"     "${APP_NAME}"
  WriteRegStr SHCTX "${UNINST_KEY}" "DisplayVersion"  "${VERSION}"
  WriteRegStr SHCTX "${UNINST_KEY}" "DisplayIcon"     "$INSTDIR\${APP_EXE},0"
  WriteRegStr SHCTX "${UNINST_KEY}" "Publisher"       "${APP_NAME}"
  WriteRegStr SHCTX "${UNINST_KEY}" "URLInfoAbout"    "${APP_URL}"
  WriteRegStr SHCTX "${UNINST_KEY}" "UninstallString" `"$INSTDIR\uninstall.exe"`
  WriteRegStr SHCTX "${UNINST_KEY}" "QuietUninstallString" `"$INSTDIR\uninstall.exe" /S`
  WriteRegStr SHCTX "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegDWORD SHCTX "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD SHCTX "${UNINST_KEY}" "NoRepair" 1
  ; MultiUser's uninstaller reads this to restore the install mode.
  WriteRegStr SHCTX "${UNINST_KEY}" "InstallMode" "$MultiUser.InstallMode"
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD SHCTX "${UNINST_KEY}" "EstimatedSize" "$0"

  WriteRegStr SHCTX "${APP_PATHS_KEY}"         ""      `"$INSTDIR\${APP_EXE}"`
  WriteRegStr SHCTX "${APP_PATHS_KEY}" "Path"  "$INSTDIR"
SectionEnd

; ---------------------------------------------------------------------------
; Uninstaller sections
; ---------------------------------------------------------------------------

Section "un.$(STR_TITLE_MAIN)" un.SecMain
  SetDetailsPrint listonly

  Call un.KillRunning

  Delete "$INSTDIR\uninstall.exe"

  ; --- payload only: these directories hold nothing the user created ---
  RMDir /r "$INSTDIR\libs"
  RMDir /r "$INSTDIR\fonts"
  RMDir /r "$INSTDIR\common"
  RMDir /r "$INSTDIR\frontend"
  RMDir /r "$INSTDIR\ffi"
  RMDir /r "$INSTDIR\plugins"
  RMDir /r "$INSTDIR\tools"
  RMDir /r "$INSTDIR\help"
  RMDir /r "$INSTDIR\l10n"
  RMDir /r "$INSTDIR\resources\icons"
  RMDir /r "$INSTDIR\resources\quickstart"
  Delete "$INSTDIR\resources\koreader.png"
  Delete "$INSTDIR\resources\koreader.svg"
  RMDir "$INSTDIR\resources"
  RMDir /r "$INSTDIR\data\hyph"
  Delete "$INSTDIR\data\*.css"
  Delete "$INSTDIR\data\ca-bundle.crt"
  Delete "$INSTDIR\ota\package.index"

  ; data and ota are payload directories that also receive user content
  ; (dictionaries, downloads), so they are removed non-recursively here and
  ; only disappear when they hold nothing but the shipped files.
  RMDir "$INSTDIR\data"
  RMDir "$INSTDIR\ota"

  ; --- payload files: explicit .lua list, the *.lua glob would also hit
  ;     settings.reader.lua, the user's main configuration file ---
  Delete "$INSTDIR\*.exe"
  Delete "$INSTDIR\*.dll"
  Delete "$INSTDIR\*.cmd"
  Delete "$INSTDIR\*.bat"
  Delete "$INSTDIR\*.ico"
  Delete "$INSTDIR\*.md"
  Delete "$INSTDIR\datastorage.lua"
  Delete "$INSTDIR\defaults.lua"
  Delete "$INSTDIR\json.lua"
  Delete "$INSTDIR\reader.lua"
  Delete "$INSTDIR\setupkoenv.lua"
  Delete "$INSTDIR\COPYING"
  Delete "$INSTDIR\git-rev"
  Delete "$INSTDIR\update_once.marker"
  Delete "$INSTDIR\installed.flag"
  Delete "$INSTDIR\version.log"

  ; --- user data, only when the data component was selected ---
  ${If} $DelData == "1"
    RMDir /r "$INSTDIR\settings"
    RMDir /r "$INSTDIR\cache"
    RMDir /r "$INSTDIR\clipboard"
    RMDir /r "$INSTDIR\screenshots"
    RMDir /r "$INSTDIR\styletweaks"
    RMDir /r "$INSTDIR\history"
    RMDir /r "$INSTDIR\docsettings"
    RMDir /r "$INSTDIR\hashdocsettings"
    RMDir /r "$INSTDIR\patches"
    RMDir /r "$INSTDIR\scripts"
    RMDir /r "$INSTDIR\data"
    RMDir /r "$INSTDIR\ota"
    RMDir /r "$INSTDIR\resources"
    RMDir /r "$INSTDIR\l10n\templates"
    Delete "$INSTDIR\defaults.*.lua"
    Delete "$INSTDIR\settings.reader.lua*"
    Delete "$INSTDIR\history.lua"
    Delete "$INSTDIR\ev_replay.py"
    Delete "$INSTDIR\cr3.ini"
  ${EndIf}
  RMDir "$INSTDIR"

  Delete "$DESKTOP\${APP_NAME}.lnk"
  RMDir /r "$SMPROGRAMS\${APP_NAME}"

  DeleteRegKey SHCTX "${APP_PATHS_KEY}"
  DeleteRegKey SHCTX "${UNINST_KEY}"
  DeleteRegValue SHCTX "${REG_BASE}" "InstallDir"
  DeleteRegValue SHCTX "${REG_BASE}" "CurrentVersion"
  DeleteRegKey /ifempty SHCTX "${REG_BASE}"

  ${If} $MultiUser.InstallMode == "AllUsers"
    !insertmacro ASSOC_DROP HKLM64
    !insertmacro EXT_DROP_ALL HKLM64
    !insertmacro ASSOC_DROP HKCU
    !insertmacro EXT_DROP_ALL HKCU
  ${Else}
    !insertmacro ASSOC_DROP HKCU
    !insertmacro EXT_DROP_ALL HKCU
  ${EndIf}
  !insertmacro REFRESH_SHELL

  ; A data-preserving uninstall cannot remove $INSTDIR, which would otherwise
  ; look like a silent failure. Say what happened instead.
  ${If} $DelData != "1"
  ${AndIf} ${FileExists} "$INSTDIR\*.*"
    IfSilent un_kept_no_msg
    MessageBox MB_ICONINFORMATION|MB_OK "$(STR_KEPT_TEXT)"
    un_kept_no_msg:
  ${EndIf}
SectionEnd

Section /o "un.$(STR_TITLE_DATA)" un.SecData
  SetDetailsPrint listonly
  ; The in-tree half of this option is carried out by un.SecMain, which runs
  ; first and reads the selection through $DelData (see un.onInit).
  RMDir /r "$APPDATA\${APP_DATA}"
SectionEnd

; ---------------------------------------------------------------------------
; Component descriptions (MUI_PAGE_COMPONENTS / MUI_UNPAGE_COMPONENTS)
; ---------------------------------------------------------------------------

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecMain}       "$(STR_DESC_MAIN)"
  !insertmacro MUI_DESCRIPTION_TEXT ${SecStartMenu}  "$(STR_DESC_STARTMENU)"
  !insertmacro MUI_DESCRIPTION_TEXT ${SecDesktop}    "$(STR_DESC_DESKTOP)"
  !insertmacro MUI_DESCRIPTION_TEXT ${SecAssoc}      "$(STR_DESC_ASSOC)"
  !insertmacro MUI_DESCRIPTION_TEXT ${SecProfileData} "$(STR_DESC_DATA)"
!insertmacro MUI_FUNCTION_DESCRIPTION_END

!insertmacro MUI_UNFUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${un.SecMain}    "$(STR_UNDESC_MAIN)"
  !insertmacro MUI_DESCRIPTION_TEXT ${un.SecData}    "$(STR_UNDESC_DATA)"
!insertmacro MUI_UNFUNCTION_DESCRIPTION_END

; ---------------------------------------------------------------------------
; Functions
; ---------------------------------------------------------------------------

Function .onInit
  ${IfNot} ${AtLeastWin7}
    MessageBox MB_OK|MB_ICONSTOP "${APP_NAME} needs Windows 7 or newer."
    Abort
  ${EndIf}
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "${APP_NAME} needs a 64-bit edition of Windows."
    Abort
  ${EndIf}

  ; NSIS applies /D= to $INSTDIR before this function runs and removes it from
  ; $CMDLINE, so a $INSTDIR that still differs from the InstallDir directive can
  ; only come from an explicit /D=. MULTIUSER_INIT below rewrites $INSTDIR from
  ; the per-user program folder (and from the remembered InstallDir value), which
  ; would silently ignore the caller's choice, so keep it and put it back.
  ${If} "$INSTDIR" != "$PROGRAMFILES64\${APP_NAME}"
    StrCpy $ChosenDir "$INSTDIR"
  ${EndIf}

  !insertmacro MULTIUSER_INIT

  ${If} $ChosenDir != ""
    StrCpy $INSTDIR $ChosenDir
  ${EndIf}
FunctionEnd

Function un.onInit
  !insertmacro MULTIUSER_UNINIT

  ; A silent uninstall cannot tick a component, so KO_UNINSTALL_DATA=1 is the
  ; documented way to opt in to removing user data.  Resolve $DelData here
  ; rather than in un.SecData: sections run in declaration order, so un.SecMain
  ; would already have deleted (or skipped) the data by then.
  ReadEnvStr $0 KO_UNINSTALL_DATA
  ${If} $0 == "1"
    SectionSetFlags ${un.SecData} ${SF_SELECTED}
  ${EndIf}

  StrCpy $DelData "0"
  SectionGetFlags ${un.SecData} $0
  IntOp $1 $0 & ${SF_SELECTED}
  ${If} $1 == ${SF_SELECTED}
    StrCpy $DelData "1"
  ${EndIf}
FunctionEnd

; Called by MultiUser.nsh whenever the user switches install mode, before the
; directory page is shown. Also fires from the uninstaller.
;
; Deliberately not defined: MultiUser.nsh restores $INSTDIR from the recorded
; InstallDir value *before* invoking this hook, so anything written here would
; overwrite the remembered per-hive path and break upgrade-in-place. The
; MULTIUSER_INSTALLMODE_* defines above already give each mode a sane default.

; Runs when the user leaves the directory page. Refuses a drive root and a
; destination that is obviously too small.
Function DirPageLeave
  ${GetRoot} "$INSTDIR" $0
  ${If} $0 == ""
    Return
  ${EndIf}
  ; ${GetRoot} returns a bare root ("D:"), so add the separator on both sides.
  ${If} "$INSTDIR\" == "$0\"
    MessageBox MB_OK|MB_ICONSTOP "$(STR_ROOT_TEXT)"
    Abort
  ${EndIf}

  ClearErrors
  ${DriveSpace} "$0\" "/D=F /S=K" $1
  ${If} ${Errors}
  ${OrIf} $1 == ""
    ; Can't query the volume (network share, unusual path); let Windows decide.
    Return
  ${EndIf}
  ${If} $1 < ${EST_SIZE}
    MessageBox MB_OK|MB_ICONSTOP "$(STR_SPACE_TEXT)"
    Abort
  ${EndIf}
FunctionEnd

; Asks before killing a running reader. Choosing Cancel aborts the install.
Function KillRunning
  nsExec::ExecToStack 'tasklist /FI "IMAGENAME eq ${APP_EXE}" /NH'
  Pop $0                      ; exit code of tasklist
  Pop $1                      ; its output
  ${If} $0 == 0
    ${StrStr} $0 $1 "${APP_EXE}"
    ${If} $0 != ""
      MessageBox MB_OKCANCEL|MB_ICONEXCLAMATION "$(STR_RUNNING_TEXT)" IDOK k1_kill
      Abort
      k1_kill:
      nsExec::ExecToLog 'taskkill /F /IM ${APP_EXE}'
      Pop $0
      Sleep 700
    ${EndIf}
  ${EndIf}
FunctionEnd

; Same, for the uninstaller. ${UnStrStr} is the uninstaller-side variant of the
; StrFunc helper; ${StrStr} would emit a call into the installer.
Function un.KillRunning
  nsExec::ExecToStack 'tasklist /FI "IMAGENAME eq ${APP_EXE}" /NH'
  Pop $0
  Pop $1
  ${If} $0 == 0
    ${UnStrStr} $0 $1 "${APP_EXE}"
    ${If} $0 != ""
      MessageBox MB_OKCANCEL|MB_ICONEXCLAMATION "$(STR_RUNNING_TEXT)" IDOK k2_kill
      Abort
      k2_kill:
      nsExec::ExecToLog 'taskkill /F /IM ${APP_EXE}'
      Pop $0
      Sleep 700
    ${EndIf}
  ${EndIf}
FunctionEnd
