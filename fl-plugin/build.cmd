@echo off
rem Builds the Domino Window plugin (VST2, 64-bit) with Visual Studio's C++ tools.
rem Result: "..\vst-plugin\Domino Window.dll"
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
if not exist build mkdir build
if not exist ..\vst-plugin mkdir ..\vst-plugin
cl /nologo /O2 /MT /EHsc /W4 /std:c++17 /LD /Fo:build\ "/Fe:build\Domino Window.dll" src\domino_window.cpp ^
   /link user32.lib gdi32.lib comdlg32.lib advapi32.lib || exit /b 1
copy /y "build\Domino Window.dll" "..\vst-plugin\Domino Window.dll" >nul || exit /b 1
echo Built "vst-plugin\Domino Window.dll"
