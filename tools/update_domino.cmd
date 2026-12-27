@echo off
rem Copies the English Domino into domino\ again (without the personal settings in IniFiles). The add-ons there
rem (version.dll, addons\ and themes\) stay; domino-addon\build.cmd makes them. If the translation has changed, the check at the
rem end says which files are different: then domino-addon\domino-files.sha256 needs their new hashes.
rem   update_domino.cmd [folder of the English Domino]   (default C:\_main\domino\olden\1.45-english)
setlocal
set "SRC=%~1"
if "%SRC%"=="" set "SRC=C:\_main\domino\olden\1.45-english"
set "DST=%~2"
if "%DST%"=="" set "DST=%~dp0..\domino"
if not exist "%SRC%\Domino.exe" (
  echo No Domino.exe in "%SRC%".
  exit /b 1
)
robocopy "%SRC%" "%DST%" /MIR /XD "%SRC%\IniFiles" "%DST%\IniFiles" "%SRC%\addons" "%DST%\addons" "%SRC%\themes" "%DST%\themes" /XF version.dll /NFL /NDL /NJH /NJS /NP
if errorlevel 8 exit /b 1
if not exist "%DST%\IniFiles" mkdir "%DST%\IniFiles"
echo Domino copied to %DST%
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\domino-addon\check-domino.ps1" "%DST%"
