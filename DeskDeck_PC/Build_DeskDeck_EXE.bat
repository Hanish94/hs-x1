@echo off
title Build Desk Deck
cd /d "%~dp0"
set PYCMD=python
where py >nul 2>nul
if not errorlevel 1 set PYCMD=py -3
%PYCMD% build_exe.py
echo.
pause
