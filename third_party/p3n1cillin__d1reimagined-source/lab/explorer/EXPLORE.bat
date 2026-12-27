@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Destiny explorer: loads you into any zone of the game, the cut ones too. README.md says how.
rem   EXPLORE.bat          start, as the launcher does it with "Test server on This PC"
rem   EXPLORE.bat this-pc  the same with the Guardian of "Our servers, hosted on this PC", from now on (back: EXPLORE.bat test)
rem   EXPLORE.bat --check  try everything out except the game itself
title Destiny explorer
mode con: cols=118 lines=46 >nul 2>&1
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0explorer\start.ps1" %*
echo.
pause
