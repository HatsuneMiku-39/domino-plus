@echo off
rem Sets up FL Studio (21 or newer) for Domino+:
rem   1. copies the Domino Link script and the templates into FL's user data folder
rem   2. makes FL's MIDI settings: inputs "1".."16" on ports 1-16 and "SysEx" on port 17, all with the
rem      Domino Link script; output "SysEx" on port 17
rem   3. live sync (FL Studio 2026 or newer): copies the Domino Live plugin into FL's program folder, and
rem      its templates. Windows asks for permission if FL is in Program Files.
rem FL saves its own settings when it closes, so it must be closed while this runs.
rem FL Studio can be installed anywhere: its own setup notes where. If it isn't found, choose FL64.exe in Domino:
rem File > Preferences > Domino+ > Program.
rem   fl-studio-setup.cmd [FL user data folder]   (default: the one FL uses, else Documents\Image-Line\FL Studio)
setlocal
if "%~1"=="/plugin" goto plugin
set "FIND=%SystemRoot%\System32\find.exe"
set "IL=HKCU\Software\Image-Line"
set "DL=HKCU\Software\Domino Link"
set "SRC=%~dp0"
set "LIVE=%~dp0..\live-sync"
set "FLDATA=%~1"
set "SELF=%~f0"

call :closed
set FLEXE=
for /f "tokens=2,*" %%A in ('reg query "%DL%" /v FlStudioExe 2^>nul ^| "%FIND%" "REG_SZ"') do if exist "%%B" set "FLEXE=%%B"
for %%H in (HKCU HKLM) do if not defined FLEXE for /f "tokens=3,*" %%A in ('reg query "%%H\Software\Image-Line\Shared\Paths" /v "FL Studio" 2^>nul ^| "%FIND%" "REG_SZ"') do if exist "%%B" set "FLEXE=%%B"

call :settings
if not defined FOUND if defined FLEXE (
  echo FL Studio opens once to make its settings. Close it again when it has loaded.
  start "" /wait "%FLEXE%"
  call :closed
  call :settings
)
if not defined FOUND (
  echo No settings of FL Studio 21 or newer found: start FL Studio once, close it, and run this again.
  pause
  exit /b 1
)

echo 1. Script and templates
if "%FLDATA%"=="" for /f "tokens=3,*" %%A in ('reg query "%IL%\Shared\Paths" /v "Shared data" 2^>nul ^| "%FIND%" "REG_SZ"') do for %%D in ("%%B\.") do if exist "%%~fD\FL Studio\" set "FLDATA=%%~fD\FL Studio"
if "%FLDATA%"=="" for /f "usebackq delims=" %%D in (`powershell -NoProfile -Command "[Environment]::GetFolderPath('MyDocuments')"`) do set "FLDATA=%%D\Image-Line\FL Studio"
xcopy /y /i /q "%SRC%fl-studio-script\Domino Link" "%FLDATA%\Settings\Hardware\Domino Link" >nul || goto failed
xcopy /y /i /q /s "%SRC%fl-studio-templates" "%FLDATA%\Projects\Templates\Domino" >nul || goto failed
echo    "%FLDATA%\Settings\Hardware\Domino Link"
echo    "%FLDATA%\Projects\Templates\Domino"

echo 2. MIDI settings
for /f "delims=" %%K in ('reg query "%IL%" 2^>nul ^| findstr /r /c:"\\FL Studio [0-9][0-9]*$"') do (
  for /f "tokens=3" %%V in ("%%~nxK") do if %%V geq 21 (
    call :flmidi "%%K" || goto failed
  )
)

echo 3. Live sync
set LIVEOK=
call :live
if defined LIVEOK (
  echo Done. In FL Studio: File, New from template, Domino. For live sync, take a Domino Live template.
) else (
  echo Done, without live sync. In FL Studio: File, New from template, Domino.
)
pause
exit /b 0

:closed
for %%E in (FL64.exe FL.exe) do (
  tasklist /fi "imagename eq %%E" | "%FIND%" /i "%%E" >nul && (echo FL Studio is running. Close it, then press a key here. & pause >nul & goto closed)
)
exit /b 0

:settings
set FOUND=
for /f "delims=" %%K in ('reg query "%IL%" 2^>nul ^| findstr /r /c:"\\FL Studio [0-9][0-9]*$"') do (
  for /f "tokens=3" %%V in ("%%~nxK") do if %%V geq 21 set FOUND=1
)
exit /b 0

:flmidi
set "K=%~1\Devices"
for /l %%N in (1,1,16) do (
  reg add "%K%\MIDI input\%%N" /v Type /t REG_SZ /d "-3" /f >nul || exit /b 1
  reg add "%K%\MIDI input\%%N" /v ScriptFolder /t REG_SZ /d "Domino Link" /f >nul || exit /b 1
  reg add "%K%\MIDI input\%%N" /v Port /t REG_SZ /d "%%N" /f >nul || exit /b 1
  reg add "%K%\MIDI input\%%N" /v Enabled /t REG_SZ /d "1" /f >nul || exit /b 1
)
reg add "%K%\MIDI input\SysEx" /v Type /t REG_SZ /d "-3" /f >nul || exit /b 1
reg add "%K%\MIDI input\SysEx" /v ScriptFolder /t REG_SZ /d "Domino Link" /f >nul || exit /b 1
reg add "%K%\MIDI input\SysEx" /v Port /t REG_SZ /d "17" /f >nul || exit /b 1
reg add "%K%\MIDI input\SysEx" /v Enabled /t REG_SZ /d "1" /f >nul || exit /b 1
reg add "%K%\MIDI output\SysEx" /v Port /t REG_SZ /d "17" /f >nul || exit /b 1
reg add "%K%\MIDI output\SysEx" /v Sync /t REG_SZ /d "0" /f >nul || exit /b 1
echo    %~nx1
exit /b 0

rem Never stops the rest: without live sync everything else still works
:live
if not defined FLEXE (echo    FL Studio wasn't found. In Domino, choose it under File, Preferences, Domino+, Program. Then run this again. & exit /b 0)
set FLVER=0
for /f %%V in ('powershell -NoProfile -Command "(Get-Item -LiteralPath $env:FLEXE).VersionInfo.FileMajorPart"') do set "FLVER=%%V"
if %FLVER% lss 26 (echo    Needs FL Studio 2026, left out. & exit /b 0)
for %%F in ("%FLEXE%") do set "EFFECTS=%%~dpFPlugins\Fruity\Effects"
if not exist "%EFFECTS%\" (echo    "%EFFECTS%" is missing. By hand: see live-sync\README.md & exit /b 0)
call :copyplugin 2>nul
call :same && goto haveplugin
echo    Windows asks for permission to copy the plugin into FL's program folder: click Yes.
powershell -NoProfile -Command "$q=[string][char]34; try { Start-Process cmd.exe -ArgumentList ('/c ' + $q + $q + $env:SELF + $q + ' /plugin ' + $q + $env:EFFECTS + $q + $q) -Verb RunAs -Wait -WindowStyle Hidden } catch { exit 1 }"
call :same || (echo    The plugin couldn't be copied. Run this again and click Yes. & exit /b 0)
:haveplugin
xcopy /y /i /q /s "%LIVE%\fl-studio-templates" "%FLDATA%\Projects\Templates\Domino" >nul || (echo    The templates couldn't be copied. & exit /b 0)
echo    "%EFFECTS%\Domino Live"
rem Which Domino the plugins open. A choice that was made already stays.
set DOMINO=
for /f "tokens=2,*" %%A in ('reg query "%DL%" /v DominoExe 2^>nul ^| "%FIND%" "REG_SZ"') do if exist "%%B" set "DOMINO=%%B"
if not defined DOMINO for %%F in ("%SRC%..\domino\Domino.exe") do if exist "%%~fF" (
  reg add "%DL%" /v DominoExe /t REG_SZ /d "%%~fF" /f >nul && set "DOMINO=%%~fF"
)
if defined DOMINO echo    Domino Live opens "%DOMINO%"
set LIVEOK=1
exit /b 0

:copyplugin
xcopy /y /i /q "%LIVE%\dist\Domino Live" "%EFFECTS%\Domino Live" >nul 2>nul
exit /b

:same
fc /b "%LIVE%\dist\Domino Live\Domino Live_x64.dll" "%EFFECTS%\Domino Live\Domino Live_x64.dll" >nul 2>nul && fc /b "%LIVE%\dist\Domino Live\Plugin.nfo" "%EFFECTS%\Domino Live\Plugin.nfo" >nul 2>nul
exit /b

rem Runs with permission from Windows: fl-studio-setup.cmd /plugin "<FL Studio>\Plugins\Fruity\Effects"
:plugin
set "LIVE=%~dp0..\live-sync"
set "EFFECTS=%~2"
call :copyplugin
exit /b

:failed
echo Something went wrong: the settings couldn't be made.
pause
exit /b 1
