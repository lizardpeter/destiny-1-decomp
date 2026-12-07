@echo off
setlocal
title Destiny 1 + Destiny 2 archive
cd /d "%~dp0"

rem Where everything goes. Keep it short: Windows dislikes very long paths.
set "OUT=%~d0\DestinyArchive"
set "ACCOUNT=Dattowatto"

rem Find Python 3 (the "py" launcher first, then "python").
set "PY="
py -3 --version >nul 2>&1
if not errorlevel 1 set "PY=py -3"
if not defined PY (
    python --version >nul 2>&1
    if not errorlevel 1 set "PY=python"
)
if not defined PY (
    echo Python 3 is not installed.
    echo Install it from https://www.python.org/downloads/ ^(tick "Add python.exe to PATH"^),
    echo or run:  winget install Python.Python.3.12
    echo then double-click this file again.
    pause
    exit /b 1
)

rem The Bungie API key lives only in this window, never saved anywhere.
if not defined BUNGIE_API_KEY (
    for /f "usebackq delims=" %%K in (`powershell -NoProfile -Command "$s = Read-Host 'Paste your Bungie API key (hidden)' -AsSecureString; [Runtime.InteropServices.Marshal]::PtrToStringBSTR([Runtime.InteropServices.Marshal]::SecureStringToBSTR($s))"`) do set "BUNGIE_API_KEY=%%K"
)
if not defined BUNGIE_API_KEY (
    echo No key entered.
    pause
    exit /b 1
)

echo.
echo Downloading everything for Destiny 1 and Destiny 2 into %OUT%
echo (roughly 30 GB; it can take many hours). Close the window to stop;
echo double-click this file again later and it carries on where it left off.
echo.

%PY% -I -X utf8 "%~dp0bungie_archive.py" "%OUT%" --games d1,d2 --langs all --account %ACCOUNT% --threads 8
echo.
if errorlevel 1 (
    echo Something went wrong: see the messages above. Running this again resumes.
) else (
    echo Done. Each game folder has index.tsv ^(every file^) and failed.tsv ^(anything that could not be fetched^).
    echo Run this again to retry anything in failed.tsv.
)
pause
