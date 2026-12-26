@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Voices for Fazbear's Hunt
chcp 65001 >nul 2>&1
rem Puts the voice files for Aizen and Bendy into Garry's Mod. Only the person who hosts needs them.
rem It takes the files that are next to it. If there are none it gets them from github.com/Nisshyn
set "HERE=%~dp0"
set "BIN=garrysmod\lua\bin"
set "SYS=%SystemRoot%\System32"
set "TMPD=%TEMP%\fh_voices_%RANDOM%"
set "AIZEN=https://github.com/Nisshyn/aizen-voices/releases/latest/download/Aizen_Voices.zip"
set "BENDY=https://github.com/Nisshyn/bendy-karaoke/releases/latest/download/Bendy_Karaoke.zip"
echo.

:running
"%SYS%\tasklist.exe" 2>nul | "%SYS%\findstr.exe" /i /b "gmod.exe gmod_win64.exe hl2.exe" >nul
if errorlevel 1 goto closed
echo   Garry's Mod is running. Close it, then press any key here
pause >nul
goto running

:closed
set "GM="
set "MAYBE="
set "STEAM="
for /f "tokens=2,*" %%A in ('reg query "HKCU\Software\Valve\Steam" /v SteamPath 2^>nul') do set "STEAM=%%B"
if not defined STEAM for /f "tokens=2,*" %%A in ('reg query "HKLM\SOFTWARE\WOW6432Node\Valve\Steam" /v InstallPath 2^>nul') do set "STEAM=%%B"
if not defined STEAM goto ask
set "STEAM=%STEAM:/=\%"
call :lib "%STEAM%"
if exist "%STEAM%\steamapps\libraryfolders.vdf" for /f "usebackq tokens=1,*" %%A in ("%STEAM%\steamapps\libraryfolders.vdf") do if %%A=="path" call :lib %%B
if not defined GM if defined MAYBE set "GM=%MAYBE%"
:ask
if defined GM goto found
echo   I couldn't find Garry's Mod by myself
echo   In Steam right click Garry's Mod, Manage, Browse local files. Copy the folder's address from the top
set "P="
set /p "P=  Paste it here and press Enter: "
if not defined P goto end
set "P=%P:"=%"
if exist "%P%\garrysmod\gameinfo.txt" set "GM=%P%"
if exist "%P%\gameinfo.txt" if exist "%P%\..\garrysmod\gameinfo.txt" set "GM=%P%\.."
if not defined GM echo   There is no Garry's Mod in that folder
goto ask

:found
echo   Garry's Mod is in "%GM%"
echo.
set "WORDS=yes"
if exist "%HERE%%BIN%\fhwords\ru.onnx" goto chosen
call :big "%GM%\%BIN%"
if defined BIG goto chosen
echo   1 = voices for Aizen and the words for Bendy's karaoke, 267 MB
echo   2 = only the voices for Aizen, less than 1 MB
"%SYS%\choice.exe" /c 12 /n /m "  Press 1 or 2: "
if errorlevel 2 set "WORDS="
echo.
:chosen

rem ---- Bendy's part first, because the voice files next to it can be older ones
if not defined WORDS goto small
if exist "%HERE%%BIN%\fhwords\ru.onnx" goto big_here
if defined BIG goto small
echo   Getting Bendy's part, 267 MB
call :get "%BENDY%" bendy
if errorlevel 1 goto no_net
echo   Copying
call :put "%TMPD%\bendy\%BIN%"
if errorlevel 1 goto no_room
goto small
:big_here
echo   Copying Bendy's part, about 370 MB
call :put "%HERE%%BIN%"
if errorlevel 1 goto no_room

:small
set "SRC=%HERE%%BIN%"
if exist "%SRC%\gmsv_fhvoice_win64.dll" goto small_here
echo   Getting Aizen's part
call :get "%AIZEN%" aizen
if errorlevel 1 goto no_net
set "SRC=%TMPD%\aizen\%BIN%"
:small_here
if not exist "%GM%\%BIN%" md "%GM%\%BIN%"
for %%F in (gmsv_fhvoice_win64.dll gmsv_fhvoice_win32.dll) do copy /y "%SRC%\%%F" "%GM%\%BIN%\%%F" >nul

rem ---- the words of the songs, if somebody has put them next to this file
if not exist "%GM%\garrysmod\data\fh_bendy" md "%GM%\garrysmod\data\fh_bendy"
for %%L in (en ru) do for %%T in (txt txt.txt) do if exist "%HERE%%%L.%%T" copy /y "%HERE%%%L.%%T" "%GM%\garrysmod\data\fh_bendy\%%L.txt" >nul

rem ---- an antivirus needs a moment to take something away again
"%SYS%\ping.exe" -n 5 127.0.0.1 >nul 2>&1
set "BAD="
for %%F in (gmsv_fhvoice_win64.dll gmsv_fhvoice_win32.dll) do call :same %%F
if defined BAD goto lost
call :big "%GM%\%BIN%"
if defined WORDS if not defined BIG goto lost

echo.
echo   DONE
echo.
echo   Aizen's voices    ok
if not defined BIG goto finished
echo   Bendy's words     ok
set "TEXTS=ok"
if not exist "%GM%\garrysmod\data\fh_bendy\en.txt" if not exist "%GM%\garrysmod\data\fh_bendy\ru.txt" set "TEXTS=missing. Put en.txt and ru.txt next to this file and start it again"
echo   Texts of songs    %TEXTS%
:finished
echo.
echo   Now start Garry's Mod and host. If Steam asks take the 64-bit one
echo   Half a minute later the chat tells you whether it works
goto end

:lost
echo.
echo   STOPPED. The files didn't stay in "%GM%\%BIN%"
echo   Your antivirus took them away. Allow them there and start this file again
goto end
:no_room
echo.
echo   STOPPED. The files couldn't be copied into "%GM%\%BIN%"
echo   It needs 400 MB of free space there
goto end
:no_net
echo.
echo   STOPPED. The download didn't work. Try it again, or get the zip with your browser from
echo   https://github.com/Nisshyn/aizen-voices/releases/latest
echo   https://github.com/Nisshyn/bendy-karaoke/releases/latest
echo   and start INSTALL.bat after you've unzipped it
:end
cd /d "%HERE%"
if exist "%TMPD%" rd /s /q "%TMPD%"
echo.
pause
exit /b

rem ---- is there a Garry's Mod in this Steam folder? The one Steam knows about counts, an old leftover folder only if there's nothing else
:lib
if defined GM exit /b
if not exist "%~1\steamapps\common\GarrysMod\garrysmod\gameinfo.txt" exit /b
set "MAYBE=%~1\steamapps\common\GarrysMod"
if exist "%~1\steamapps\appmanifest_4000.acf" set "GM=%~1\steamapps\common\GarrysMod"
exit /b

rem ---- is what lies in the game the same as what was put there?
:same
if not exist "%GM%\%BIN%\%1" set "BAD=%1"
for %%X in ("%SRC%\%1") do for %%Y in ("%GM%\%BIN%\%1") do if not "%%~zX"=="%%~zY" set "BAD=%1"
exit /b

rem ---- BIG = everything for Bendy's words is in this folder
:big
set "BIG=yes"
for %%F in (gmsv_fhwords_win64.dll fhwords\en.txt fhwords\ru.txt) do if not exist "%~1\%%F" set "BIG="
call :least "%~1\fhwords\onnxruntime.dll" 10000000
call :least "%~1\fhwords\en.onnx" 100000000
call :least "%~1\fhwords\ru.onnx" 200000000
exit /b
:least
if not exist "%~1" set "BIG="& exit /b
if %~z1 LSS %2 set "BIG="
exit /b

rem ---- %1 = address of a zip, %2 = folder it's unpacked into
:get
if not exist "%SYS%\curl.exe" exit /b 1
if not exist "%SYS%\tar.exe" exit /b 1
md "%TMPD%\%2" 2>nul
if not exist "%TMPD%\%2" exit /b 1
cd /d "%TMPD%\%2"
"%SYS%\curl.exe" -L --fail --retry 3 --connect-timeout 20 --progress-bar -o a.zip "%~1"
if not errorlevel 1 goto unpack
"%SYS%\curl.exe" -L --fail --retry 3 --connect-timeout 20 --progress-bar --ssl-revoke-best-effort -o a.zip "%~1"
if errorlevel 1 exit /b 1
:unpack
"%SYS%\tar.exe" -xf a.zip
if errorlevel 1 exit /b 1
del a.zip
if not exist "%BIN%\gmsv_fhvoice_win64.dll" exit /b 1
exit /b 0

rem ---- Bendy's part, %1 = the folder it's in
:put
if not exist "%GM%\%BIN%\fhwords" md "%GM%\%BIN%\fhwords"
set "FULL="
for %%F in (gmsv_fhwords_win64.dll fhwords\onnxruntime.dll fhwords\en.onnx fhwords\en.txt fhwords\ru.onnx fhwords\ru.txt) do call :copy_one "%~1" %%F
if defined FULL exit /b 1
exit /b 0
:copy_one
copy /y "%~1\%2" "%GM%\%BIN%\%2" >nul
if errorlevel 1 set "FULL=yes"
exit /b
