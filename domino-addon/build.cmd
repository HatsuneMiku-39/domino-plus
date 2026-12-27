@echo off
rem Builds our part of Domino+ (64-bit) with Visual Studio's C++ tools and puts it next to Domino:
rem   ..\domino\version.dll               the loader
rem   ..\domino\addons\Domino Link.dll    everything except live sync
rem   ..\domino\addons\Domino Themes.dll  dark mode and custom themes
rem   ..\domino\addons\Domino Size.dll    makes all of Domino larger
rem   ..\domino\addons\Domino Live.dll    live sync, only loaded when FL Studio asks for it
rem Then it checks that Domino's own files are still original.
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VS="
for /f "usebackq delims=" %%i in (`^""%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath^"`) do set "VS=%%i"
if not defined VS (
  echo Visual Studio with the C++ tools was not found.
  exit /b 1
)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
for %%d in (build build\loader build\link build\live build\themes build\size ..\domino\addons) do if not exist %%d mkdir %%d
set "OPT=/nologo /O2 /MT /EHsc /W4 /wd4505 /std:c++17"
ml64 /nologo /c /Fo build\loader\proxy_stubs.obj loader\proxy_stubs.asm || exit /b 1
cl %OPT% /LD /Fo:build\loader\ /Fe:build\loader\version.dll loader\loader.cpp build\loader\proxy_stubs.obj ^
   /link /DEF:loader\version.def || exit /b 1
cl %OPT% /LD /Fo:build\link\ "/Fe:build\link\Domino Link.dll" domino-link\domino_link.cpp ^
   /link user32.lib gdi32.lib winmm.lib advapi32.lib shell32.lib cfgmgr32.lib || exit /b 1
cl %OPT% /LD /Fo:build\live\ "/Fe:build\live\Domino Live.dll" domino-live\domino_live_addon.cpp ^
   /link user32.lib winmm.lib || exit /b 1
cl %OPT% /LD /Fo:build\themes\ "/Fe:build\themes\Domino Themes.dll" domino-themes\domino_themes.cpp ^
   /link user32.lib gdi32.lib advapi32.lib comdlg32.lib || exit /b 1
cl %OPT% /LD /Fo:build\size\ "/Fe:build\size\Domino Size.dll" domino-size\domino_size.cpp ^
   /link user32.lib gdi32.lib advapi32.lib || exit /b 1
cl %OPT% /Fo:build\ /Fe:build\tempo_test.exe tests\tempo_test.cpp || exit /b 1
copy /y build\loader\version.dll ..\domino\version.dll >nul || exit /b 1
copy /y "build\link\Domino Link.dll" "..\domino\addons\Domino Link.dll" >nul || exit /b 1
copy /y "build\live\Domino Live.dll" "..\domino\addons\Domino Live.dll" >nul || exit /b 1
copy /y "build\themes\Domino Themes.dll" "..\domino\addons\Domino Themes.dll" >nul || exit /b 1
copy /y "build\size\Domino Size.dll" "..\domino\addons\Domino Size.dll" >nul || exit /b 1
powershell -NoProfile -ExecutionPolicy Bypass -File check-domino.ps1 || exit /b 1
echo Built domino\version.dll and domino\addons
