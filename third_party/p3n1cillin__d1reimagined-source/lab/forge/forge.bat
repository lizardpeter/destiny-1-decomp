@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Opens Forge, the editor for your own missions, raids, Crucible maps and game modes, in your browser.
setlocal
title Forge
cd /d "%~dp0"
set "NODE=node.exe"
where node.exe >nul 2>nul
if errorlevel 1 set "NODE=%ProgramFiles%\nodejs\node.exe"
"%NODE%" -e "process.exit(process.versions.node.split('.')[0]>=20?0:1)" >nul 2>nul
if errorlevel 1 (
  echo Forge runs on Node.js 20 or newer, the program the scripts of Project Tiger run on as well. It was not found on this PC.
  echo Get it from https://nodejs.org and start Forge again.
  pause
  exit /b 1
)
"%NODE%" server.mjs
if errorlevel 1 pause
