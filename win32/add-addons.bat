@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Nuvio - Add Addons

echo ========================================================
echo   Nuvio for Windows 11 - Add Addons (Append Only)
echo ========================================================
echo.

set "TARGET="
set "NEED_COPY=0"

if defined NUVIO_ADDONS_FILE (
    set "TARGET=%NUVIO_ADDONS_FILE%"
    goto :target_ready
)

if exist "%~dp0art\addons.txt" (
    set "TARGET=%~dp0art\addons.txt"
    goto :target_ready
)

if exist "%~dp0nuvio-native.exe" (
    if not exist "%~dp0art" mkdir "%~dp0art" >nul 2>&1
    set "TARGET=%~dp0art\addons.txt"
    goto :target_ready
)

if exist "%~dp0addons.txt" (
    if /I "%~dp0"=="%LOCALAPPDATA%\Programs\Nuvio\art\" (
        set "TARGET=%~dp0addons.txt"
        goto :target_ready
    )
)

if exist "%LOCALAPPDATA%\Programs\Nuvio\art" (
    set "TARGET=%LOCALAPPDATA%\Programs\Nuvio\art\addons.txt"
    goto :target_ready
)

if exist "%LOCALAPPDATA%\Programs\Nuvio\nuvio-native.exe" (
    mkdir "%LOCALAPPDATA%\Programs\Nuvio\art" >nul 2>&1
    set "TARGET=%LOCALAPPDATA%\Programs\Nuvio\art\addons.txt"
    goto :target_ready
)

set "TARGET=%~dp0addons.txt"
set "NEED_COPY=1"

:target_ready
echo Target addons file:
echo   %TARGET%
echo.
if "%NEED_COPY%"=="1" (
    echo [Note] Nuvio install folder was not auto-detected.
    echo        This script will create/append addons.txt here.
    echo        Afterwards, paste it into:
    echo          ^<Your Nuvio Folder^>\art\addons.txt
    echo        ^(Default installer location: %LOCALAPPDATA%\Programs\Nuvio\art\addons.txt^)
    echo.
)

set "TAB=	"

:add_loop
set "ADDON_NAME="
set "ADDON_URL="
set "ADDON_TYPE="
set "ADDON_FLAGS="

set /p "ADDON_NAME=Enter Addon Name (e.g. Torrentio): "
if not defined ADDON_NAME (
    echo Name cannot be empty.
    goto :add_loop
)

set /p "ADDON_URL=Enter Addon URL (manifest.json): "
if not defined ADDON_URL (
    echo URL cannot be empty.
    goto :add_loop
)

:ask_type
echo.
echo Select type for "%ADDON_NAME%":
echo   1. Addon    (Streams / Movies ^& Shows)
echo   2. Catalog  (Lists / Home rows)
echo   3. Subtitle (Subtitles)
set /p "ADDON_TYPE=Enter 1, 2, or 3: "

if "%ADDON_TYPE%"=="1" set "ADDON_FLAGS=1	0	0" & goto :do_append
if "%ADDON_TYPE%"=="2" set "ADDON_FLAGS=0	1	0" & goto :do_append
if "%ADDON_TYPE%"=="3" set "ADDON_FLAGS=0	0	1" & goto :do_append
echo Invalid choice. Please enter 1, 2, or 3.
goto :ask_type

:do_append
setlocal EnableDelayedExpansion
set "U=!ADDON_URL!"
set "U=!U:"=!"
if /I "!U:~0,10!"=="stremio://" set "U=https://!U:~10!"
for %%F in ("!TARGET!") do if not exist "%%~dpF" mkdir "%%~dpF" >nul 2>&1
>> "!TARGET!" echo(!ADDON_NAME!!TAB!!U!!TAB!!ADDON_FLAGS!
echo [+] Appended: !ADDON_NAME! ^(!U!^)
endlocal

echo.
set "AGAIN="
set /p "AGAIN=Add another addon? (Y/N): "
if /I "%AGAIN%"=="Y" goto :add_loop
if /I "%AGAIN%"=="YES" goto :add_loop

echo.
echo ========================================================
echo Done! Saved addons to:
echo   %TARGET%
if "%NEED_COPY%"=="1" (
    echo.
    echo Copy and paste this file to:
    echo   ^<Your Nuvio Folder^>\art\addons.txt
    echo   ^(Default: %LOCALAPPDATA%\Programs\Nuvio\art\addons.txt^)
) else (
    echo Restart Nuvio to load your newly added addons.
)
echo ========================================================
if not defined NUVIO_ADDONS_NOPAUSE pause
endlocal
