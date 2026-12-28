Target amd64-unicode
RequestExecutionLevel user
SetCompressor /SOLID lzma

!include MUI2.nsh

!define PRODUCT "qKotia"
!define VERSION "2.027"
!define INSTALL_KEY "Software\qKotia\Installer"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\qKotia"

Name "${PRODUCT} ${VERSION} (x64)"
OutFile "${OUTPUT}"
InstallDir "$LOCALAPPDATA\Programs\qKotia"
InstallDirRegKey HKCU "${INSTALL_KEY}" "Path"
VIProductVersion "2.0.27.0"
VIAddVersionKey "ProductName" "${PRODUCT}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "FileVersion" "2.0.27.0"
VIAddVersionKey "FileDescription" "qKotia Windows x64 Setup"
VIAddVersionKey "LegalCopyright" "The qKotia developers"

!define MUI_ICON "pixmaps\bitcoin.ico"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "Italian"
!insertmacro MUI_LANGUAGE "English"

Function .onInit
    SetRegView 64
FunctionEnd

; Keep the install and uninstall file lists in sync without deleting user files.
!macro AppFiles action
    !insertmacro ${action} "." "kotia-qt.exe"
    !insertmacro ${action} "." "kotiad.exe"
    !insertmacro ${action} "." "kotia-cli.exe"
    !insertmacro ${action} "." "kotia-tx.exe"
    !insertmacro ${action} "." "libbitcoinconsensus-0.dll"
    !insertmacro ${action} "." "Qt6Core.dll"
    !insertmacro ${action} "." "Qt6Gui.dll"
    !insertmacro ${action} "." "Qt6Network.dll"
    !insertmacro ${action} "." "Qt6Widgets.dll"
    !insertmacro ${action} "." "libb2-1.dll"
    !insertmacro ${action} "." "libbrotlicommon.dll"
    !insertmacro ${action} "." "libbrotlidec.dll"
    !insertmacro ${action} "." "libbz2-1.dll"
    !insertmacro ${action} "." "libcrypto-3-x64.dll"
    !insertmacro ${action} "." "libdouble-conversion.dll"
    !insertmacro ${action} "." "libfreetype-6.dll"
    !insertmacro ${action} "." "libgcc_s_seh-1.dll"
    !insertmacro ${action} "." "libglib-2.0-0.dll"
    !insertmacro ${action} "." "libgraphite2.dll"
    !insertmacro ${action} "." "libharfbuzz-0.dll"
    !insertmacro ${action} "." "libiconv-2.dll"
    !insertmacro ${action} "." "libicudt78.dll"
    !insertmacro ${action} "." "libicuin78.dll"
    !insertmacro ${action} "." "libicuuc78.dll"
    !insertmacro ${action} "." "libintl-8.dll"
    !insertmacro ${action} "." "libjpeg-8.dll"
    !insertmacro ${action} "." "libmd4c.dll"
    !insertmacro ${action} "." "libpcre2-16-0.dll"
    !insertmacro ${action} "." "libpcre2-8-0.dll"
    !insertmacro ${action} "." "libpng16-16.dll"
    !insertmacro ${action} "." "libssp-0.dll"
    !insertmacro ${action} "." "libssl-3-x64.dll"
    !insertmacro ${action} "." "libstdc++-6.dll"
    !insertmacro ${action} "." "libwinpthread-1.dll"
    !insertmacro ${action} "." "libzstd.dll"
    !insertmacro ${action} "." "zlib1.dll"
    !insertmacro ${action} "." "qt.conf"
    !insertmacro ${action} "." "BUILD-INFO.txt"
    !insertmacro ${action} "." "third-party-licenses.zip"
    !insertmacro ${action} "plugins\platforms" "qwindows.dll"
    !insertmacro ${action} "plugins\styles" "qmodernwindowsstyle.dll"
    !insertmacro ${action} "plugins\tls" "qcertonlybackend.dll"
    !insertmacro ${action} "plugins\tls" "qopensslbackend.dll"
    !insertmacro ${action} "plugins\tls" "qschannelbackend.dll"
    !insertmacro ${action} "plugins\imageformats" "qgif.dll"
    !insertmacro ${action} "plugins\imageformats" "qico.dll"
    !insertmacro ${action} "plugins\imageformats" "qjpeg.dll"
!macroend

!macro InstallAppFile folder name
    SetOutPath "$INSTDIR\${folder}"
    File "${PAYLOAD}/${folder}/${name}"
!macroend

!macro RemoveAppFile folder name
    Delete "$INSTDIR\${folder}\${name}"
!macroend

Section
    !insertmacro AppFiles InstallAppFile
    SetOutPath "$INSTDIR"
    File /oname=COPYING.txt "../COPYING"
    WriteUninstaller "$INSTDIR\uninstall.exe"

    CreateDirectory "$SMPROGRAMS\qKotia"
    CreateShortcut "$SMPROGRAMS\qKotia\qKotia.lnk" "$INSTDIR\kotia-qt.exe"
    WriteRegStr HKCU "${INSTALL_KEY}" "Path" "$INSTDIR"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayName" "${PRODUCT} ${VERSION} (x64)"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\kotia-qt.exe"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
    WriteRegStr HKCU "${UNINSTALL_KEY}" "URLInfoAbout" "https://github.com/eleonoraandrea/qKotia"
    WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoModify" 1
    WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoRepair" 1
SectionEnd

Function un.onInit
    SetRegView 64
FunctionEnd

Section "Uninstall"
    Delete "$SMPROGRAMS\qKotia\qKotia.lnk"
    RMDir "$SMPROGRAMS\qKotia"
    !insertmacro AppFiles RemoveAppFile
    RMDir "$INSTDIR\plugins\imageformats"
    RMDir "$INSTDIR\plugins\platforms"
    RMDir "$INSTDIR\plugins\styles"
    RMDir "$INSTDIR\plugins\tls"
    RMDir "$INSTDIR\plugins"
    Delete "$INSTDIR\COPYING.txt"
    Delete "$INSTDIR\uninstall.exe"
    RMDir "$INSTDIR"
    DeleteRegKey HKCU "${INSTALL_KEY}"
    DeleteRegKey HKCU "${UNINSTALL_KEY}"
SectionEnd
