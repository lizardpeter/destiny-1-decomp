@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Opens the item maker in your browser. It uses the Python of the release it belongs to (mod.json), else the one on this PC.
setlocal
title Item maker
cd /d "%~dp0"
set "APP=%D1_ITEM_MAKER_APP%"
if not defined APP for /f "usebackq delims=" %%a in (`powershell -NoProfile -Command "(Get-Content -Raw mod.json | ConvertFrom-Json).app"`) do set "APP=%%a"
if not defined APP set "APP=..\.."
set "APP=%APP:/=\%"
set "PY=%APP%\bin\python\python.exe"
if exist "%PY%" goto start
set "PY=py.exe"
where py.exe >nul 2>nul
if errorlevel 1 set "PY=python.exe"
:start
"%PY%" item_maker.py %*
if errorlevel 1 pause
