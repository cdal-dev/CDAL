@echo off
rem Double-click this file to turn automatic CDAL updates on or off, or to change how they run.
rem When on, CDAL checks for new data for your game version and installs it (never while the game runs).
title Keep CDAL updated
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0update-data.ps1" -Toggle %*
set rc=%errorlevel%
rem 0 = done, 3 = the tool stopped and already said why. Anything else: PowerShell itself failed.
if not "%rc%"=="0" if not "%rc%"=="3" pause
exit /b %rc%
