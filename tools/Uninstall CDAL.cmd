@echo off
rem Double-click this file to remove CDAL and BSX from the game. It asks first.
rem It also turns automatic updates off. Other mods, the ASI loader and your BSX scripts and settings stay.
title Uninstall CDAL
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0update-data.ps1" -UninstallCdal %*
set rc=%errorlevel%
rem 0 = done, 3 = the tool stopped and already said why. Anything else: PowerShell itself failed.
if not "%rc%"=="0" if not "%rc%"=="3" pause
exit /b %rc%
