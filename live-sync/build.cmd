@echo off
rem Builds the Domino Live plugin (native FL Studio effect, 64-bit) with Visual Studio's C++ tools.
rem Result: "dist\Domino Live\Domino Live_x64.dll"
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
if not exist "dist\Domino Live" mkdir "dist\Domino Live"
cl /nologo /O2 /MT /EHsc /W4 /utf-8 /std:c++17 /LD /Fo:build\ "/Fe:build\Domino Live_x64.dll" src\domino_live.cpp ^
   /link user32.lib gdi32.lib comdlg32.lib advapi32.lib ole32.lib || exit /b 1
copy /y "build\Domino Live_x64.dll" "dist\Domino Live\Domino Live_x64.dll" >nul || exit /b 1
echo Built "dist\Domino Live\Domino Live_x64.dll"
