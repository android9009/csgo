@echo off
setlocal
rem MYRUST - lists EVERY file with its full path. Nothing else.
rem Double click, or: scan_myrust.bat "D:\path\to\client"
set "TARGET=C:\MYRUST"
if not "%~1"=="" set "TARGET=%~1"
set "OUT=%~dp0myrust_scan.txt"
if exist "%OUT%" del "%OUT%" >nul 2>&1
if not exist "%TARGET%\" goto notfound
chcp 65001 >nul
dir /s /b /a-d "%TARGET%" > "%OUT%"
echo.
echo Saved: "%OUT%"
pause
exit /b 0

:notfound
echo [!] Folder not found: %TARGET%
echo     Run as: scan_myrust.bat "D:\path\to\client"
pause
exit /b 1
