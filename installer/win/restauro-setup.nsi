; FCP RESTAURO - setup per Windows (NSIS, compilato sul Mac con makensis), 09/12/2026. AGPL-3.0-only
; - plugin VST3 nella cartella comune C:\Program Files\Common Files\VST3 (tutte le DAW la controllano);
; - l'app RESTAURO in C:\Program Files\FCP RESTAURO\app (con i modelli, letti anche dal plugin);
; - README, LEGGIMI, LICENSE e l'installer di FCP Factory in C:\Program Files\FCP RESTAURO, con il disinstallatore;
; - alla fine propone FCP Factory (niente domanda nelle installazioni silenziose).
; makensis -DVERSION=1.0.1 -DSRC=<cartella con FCP RESTAURO.vst3, i txt e FCP-Factory-win-setup.exe> -DOUT=<setup.exe> restauro-setup.nsi
Unicode true
SetCompressor /SOLID lzma
!include "MUI2.nsh"
!include "x64.nsh"
Name "FCP RESTAURO ${VERSION}"
OutFile "${OUT}"
InstallDir "$PROGRAMFILES64\FCP RESTAURO"
RequestExecutionLevel admin
BrandingText "Feliciano Chiriaco Plugins"
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "FCP RESTAURO"
VIAddVersionKey "CompanyName" "Feliciano Chiriaco Plugins"
VIAddVersionKey "FileDescription" "FCP RESTAURO setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "(c) 2026 Feliciano Chiriaco Plugins - AGPL-3.0-only"
!define MUI_ABORTWARNING
!insertmacro MUI_PAGE_LICENSE "${SRC}\README - License and privacy.txt"
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Italian"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "FCP RESTAURO needs 64-bit Windows 10 or 11. / FCP RESTAURO richiede Windows 10 o 11 a 64 bit."
    Abort
  ${EndIf}
  SetRegView 64
FunctionEnd

Section "FCP RESTAURO"
  SetShellVarContext all
  SetOutPath "$INSTDIR"
  File "${SRC}\README - License and privacy.txt"
  File "${SRC}\LEGGIMI - Licenza e privacy.txt"
  File "${SRC}\LICENSE.txt"
  File "${SRC}\FCP-Factory-win-setup.exe"
  CreateDirectory "$COMMONFILES64\VST3"
  RMDir /r "$COMMONFILES64\VST3\FCP RESTAURO.vst3"
  SetOutPath "$COMMONFILES64\VST3"
  File /r "${SRC}\FCP RESTAURO.vst3"
  RMDir /r "$INSTDIR\app"
  SetOutPath "$INSTDIR\app"
  File /r "${SRC}\app\*.*"
  File "/oname=restauro.ico" "${SRC}\restauro.ico"
  CreateShortcut "$SMPROGRAMS\FCP RESTAURO.lnk" "$INSTDIR\app\FCP RESTAURO.exe" "" "$INSTDIR\app\restauro.ico"
  CreateShortcut "$DESKTOP\FCP RESTAURO.lnk" "$INSTDIR\app\FCP RESTAURO.exe" "" "$INSTDIR\app\restauro.ico"
  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall FCP RESTAURO.exe"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\FCP RESTAURO" "DisplayName" "FCP RESTAURO"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\FCP RESTAURO" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\FCP RESTAURO" "Publisher" "Feliciano Chiriaco Plugins"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\FCP RESTAURO" "URLInfoAbout" "https://felicianochiriaco.it/software-restauro.html"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\FCP RESTAURO" "UninstallString" '"$INSTDIR\Uninstall FCP RESTAURO.exe"'
  WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\FCP RESTAURO" "NoModify" 1
  WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\FCP RESTAURO" "NoRepair" 1
  IfSilent done
  MessageBox MB_YESNO|MB_ICONQUESTION "Install FCP Factory too? It is the free app to download and update all FCP software, manuals, patches and tutorials.$\r$\n$\r$\nInstallare anche FCP Factory? È l'app gratuita per scaricare e aggiornare tutti i software FCP, i manuali, le patch e i tutorial." IDNO done
  Exec '"$INSTDIR\FCP-Factory-win-setup.exe"'
  done:
SectionEnd

Section "Uninstall"
  SetShellVarContext all
  SetRegView 64
  RMDir /r "$COMMONFILES64\VST3\FCP RESTAURO.vst3"
  Delete "$INSTDIR\README - License and privacy.txt"
  Delete "$INSTDIR\LEGGIMI - Licenza e privacy.txt"
  Delete "$INSTDIR\LICENSE.txt"
  Delete "$INSTDIR\FCP-Factory-win-setup.exe"
  Delete "$INSTDIR\Uninstall FCP RESTAURO.exe"
  Delete "$SMPROGRAMS\FCP RESTAURO.lnk"
  Delete "$DESKTOP\FCP RESTAURO.lnk"
  RMDir /r "$INSTDIR\app"
  RMDir "$INSTDIR"
  DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\FCP RESTAURO"
SectionEnd
