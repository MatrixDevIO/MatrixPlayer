Unicode true
SetCompressor /SOLID lzma
SetCompressorDictSize 64

; ---------------------------------------------------------------------------
; MatrixPlayer 安装包
; 正常启动时只做一件事：把完全自绘的安装向导（setupui）释放到临时目录并运行，
; 真正的文件复制 / 快捷方式 / 卸载信息全部由向导通过本安装包的静默模式完成。
; 因此用户看到的所有界面都是自绘的，不会出现系统原生控件。
; ---------------------------------------------------------------------------

!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"

!define APP_NAME "矩阵播放器"
!define APP_NAME_EN "MatrixPlayer"
!define APP_VERSION "1.0.1"
!define APP_PUBLISHER "MatrixPlayer Project"
!define APP_EXE "MatrixPlayer.exe"
!define SOURCE_DIR "..\dist\MatrixPlayer"

Name "${APP_NAME}"
OutFile "..\dist\MatrixPlayer-Setup-${APP_VERSION}.exe"
InstallDir "$PROGRAMFILES64\MatrixPlayer"
RequestExecutionLevel user

VIProductVersion "1.0.1.0"
VIAddVersionKey "ProductName" "${APP_NAME}"
VIAddVersionKey "FileDescription" "${APP_NAME} 安装程序"
VIAddVersionKey "FileVersion" "${APP_VERSION}"
VIAddVersionKey "ProductVersion" "${APP_VERSION}"
VIAddVersionKey "LegalCopyright" "GPLv3"

; 卸载程序的界面（安装界面全部由 setupui 自绘，这里不插入任何安装页面）。
!define MUI_ICON "..\resources\app.ico"
!define MUI_UNICON "..\resources\app.ico"
!define MUI_ABORTWARNING
!define MUI_BGCOLOR "141721"
!define MUI_TEXTCOLOR "E8ECF7"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_BITMAP "assets\header.bmp"
!define MUI_HEADERIMAGE_RIGHT
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "assets\welcome.bmp"

!insertmacro MUI_UNPAGE_WELCOME
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_UNPAGE_FINISH

!insertmacro MUI_LANGUAGE "SimpChinese"

; ---------------------------------------------------------------------------
; 启动逻辑
; ---------------------------------------------------------------------------
Function .onInit
    IfSilent silentInit

    ; ---- 正常模式：释放自绘安装向导并等待其结束 ----
    InitPluginsDir
    SetOutPath "$PLUGINSDIR\setupui"
    File /r "setupui\dist\*.*"
    SetOutPath "$PLUGINSDIR"
    ExecWait '"$PLUGINSDIR\setupui\MatrixPlayerSetupUI.exe" --payload "$EXEPATH"'
    Quit

    silentInit:
    ; ---- 静默模式：管理员写入默认目录；普通用户回退到当前用户目录 ----
    ; 显式 /D= 指定了其他目录时保持用户选择，不强制回退。
    UserInfo::GetAccountType
    Pop $R2
    ${If} $R2 != "Admin"
        StrCmp $INSTDIR "$PROGRAMFILES64\MatrixPlayer" 0 silentInstall
        StrCpy $INSTDIR "$LOCALAPPDATA\MatrixPlayer"
    ${EndIf}

    silentInstall:
FunctionEnd

; ---------------------------------------------------------------------------
; 安装
; ---------------------------------------------------------------------------
Section "Install" SecMain
    SectionIn RO

    FileOpen $9 "$TEMP\MatrixPlayer-install.log" w
    FileWrite $9 "INSTDIR=$INSTDIR$\r$\n"
    FileWrite $9 "CMDLINE=$CMDLINE$\r$\n"
    FileWrite $9 "EXEPATH=$EXEPATH$\r$\n"
    FileClose $9

    SetOutPath "$INSTDIR"
    File /r "${SOURCE_DIR}\*.*"

    WriteUninstaller "$INSTDIR\Uninstall.exe"

    CreateDirectory "$SMPROGRAMS\${APP_NAME}"
    CreateShortCut "$SMPROGRAMS\${APP_NAME}\${APP_NAME}.lnk" "$INSTDIR\${APP_EXE}"
    CreateShortCut "$SMPROGRAMS\${APP_NAME}\卸载 ${APP_NAME}.lnk" "$INSTDIR\Uninstall.exe"
    CreateShortCut "$DESKTOP\${APP_NAME}.lnk" "$INSTDIR\${APP_EXE}"

    WriteRegStr HKCU "Software\MatrixPlayer" "InstallDir" "$INSTDIR"

    ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
    IntFmt $0 "0x%08X" $0

    UserInfo::GetAccountType
    Pop $1
    ${If} $1 == "Admin"
        WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "DisplayName" "${APP_NAME}"
        WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "DisplayVersion" "${APP_VERSION}"
        WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "Publisher" "${APP_PUBLISHER}"
        WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "DisplayIcon" "$INSTDIR\${APP_EXE}"
        WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "UninstallString" "$\"$INSTDIR\Uninstall.exe$\""
        WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "NoModify" 1
        WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "NoRepair" 1
        WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "EstimatedSize" "$0"
    ${Else}
        WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "DisplayName" "${APP_NAME}"
        WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "DisplayVersion" "${APP_VERSION}"
        WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "Publisher" "${APP_PUBLISHER}"
        WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "DisplayIcon" "$INSTDIR\${APP_EXE}"
        WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "UninstallString" "$\"$INSTDIR\Uninstall.exe$\""
        WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "NoModify" 1
        WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "NoRepair" 1
        WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer" \
            "EstimatedSize" "$0"
    ${EndIf}
SectionEnd

; ---------------------------------------------------------------------------
; 卸载
; ---------------------------------------------------------------------------
Function un.onInit
    UserInfo::GetAccountType
    Pop $0
    ${If} $0 != "Admin"
        ClearErrors
        ExecShell "runas" '"$EXEPATH"'
        IfErrors +2
        Quit
    ${EndIf}
FunctionEnd

Section "Uninstall"
    Delete "$DESKTOP\${APP_NAME}.lnk"
    Delete "$SMPROGRAMS\${APP_NAME}\${APP_NAME}.lnk"
    Delete "$SMPROGRAMS\${APP_NAME}\卸载 ${APP_NAME}.lnk"
    RMDir "$SMPROGRAMS\${APP_NAME}"

    DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer"
    DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\MatrixPlayer"
    DeleteRegKey HKLM "Software\MatrixPlayer"
    DeleteRegKey HKCU "Software\MatrixPlayer"

    RMDir /r "$INSTDIR"
SectionEnd
