@echo off
chcp 65001 >nul
setlocal EnableExtensions EnableDelayedExpansion
title cs2_collect - файлы CS2 для реверса

rem =====================================================================
rem  Копирует файлы CS2 (x64) в папку для реверса.
rem  Легаси CS:GO (32-битный: csgo.exe, bin\, csgo\bin\) не трогается:
rem  CS2 всегда лежит в game\bin\win64, оттуда и берём.
rem  Можно перетащить папку игры на этот файл - путь подхватится.
rem =====================================================================

set "ROOT=E:\SteamLibrary\steamapps\common\Counter-Strike Global Offensive"
set "DEST=C:\Users\pc\Desktop\cs2 file"

if not "%~1"=="" set "ROOT=%~1"
if not "%~2"=="" set "DEST=%~2"
if "!ROOT:~-1!"=="\" set "ROOT=!ROOT:~0,-1!"
if "!DEST:~-1!"=="\" set "DEST=!DEST:~0,-1!"

if not exist "!ROOT!\game\bin\win64\client.dll" call :find_game
set "SRC=!ROOT!\game\bin\win64"

if not exist "!SRC!\client.dll" (
    echo [X] Не нашёл файлы CS2: "!SRC!\client.dll"
    echo     Проверь путь к игре или перетащи папку игры на этот файл.
    echo     Легаси CS:GO не подходит - он 32-битный, а нужен CS2.
    echo.
    pause
    exit /b 2
)

if not exist "!DEST!" mkdir "!DEST!" >nul 2>&1
if not exist "!DEST!" (
    echo [X] Не смог создать папку "!DEST!"
    pause
    exit /b 3
)

echo игра:  !ROOT!
echo куда:  !DEST!
echo.
echo беру из game\bin\win64 - это папка CS2
echo.

set /a COPIED=0
set /a SKIPPED=0
set "REDIST=d3dcompiler_47.dll vcruntime140.dll vcruntime140_1.dll msvcp140.dll msvcp140_1.dll msvcp140_2.dll msvcp140_atomic_wait.dll msvcp140_codecvt_ids.dll concrt140.dll ucrtbase.dll steam_api64.dll d3dx9_43.dll xinput1_3.dll"

for %%F in ("!SRC!\*.dll" "!SRC!\*.exe") do (
    if exist "%%~fF" (
        set "NAME=%%~nxF"
        set "SKIPIT="
        for %%S in (!REDIST!) do if /i "!NAME!"=="%%S" set "SKIPIT=1"
        if defined SKIPIT (
            set /a SKIPPED+=1
        ) else (
            copy /y "%%~fF" "!DEST!" >nul 2>&1
            if errorlevel 1 (
                echo [X] не скопировал !NAME!
            ) else (
                echo [ok] !NAME!
                set /a COPIED+=1
            )
        )
    )
)

for %%P in ("!ROOT!\game\csgo\pak01_dir.vpk" "!ROOT!\game\core\pak01_dir.vpk") do (
    if exist "%%~fP" (
        copy /y "%%~fP" "!DEST!" >nul 2>&1
        if not errorlevel 1 (
            echo [ok] %%~nxP  ^(индекс VPK, для схем^)
            set /a COPIED+=1
        )
    )
)

set "CORE=client.dll engine2.dll schemasystem.dll tier0.dll animationsystem.dll networksystem.dll vphysics2.dll materialsystem2.dll shaderapidx11.dll scenesystem.dll rendersystemdx11.dll panorama.dll panoramauiclient.dll resourcesystem.dll filesystem_stdio.dll soundsystem.dll particles.dll meshsystem.dll pulse_system.dll matchmaking.dll server.dll host.dll steamnetworkingsockets.dll libsteam_api64.dll cs2.exe"
set "MISSING="
for %%C in (!CORE!) do if not exist "!DEST!\%%C" set "MISSING=!MISSING! %%C"

(
    echo Файлы CS2 для реверса
    echo Источник: !SRC!
    echo Куда:     !DEST!
    echo Взято из game\bin\win64 — это папка CS2.
    echo Легаси CS:GO ^(bin\, csgo\bin\^) не копировался: он 32-битный.
    echo Редистрибутивы ^(d3dcompiler, vcruntime, msvcp, steam_api64^) пропущены.
    echo.
    dir /b /o:n "!DEST!\*"
    if defined MISSING echo.
    if defined MISSING echo Не нашлось из ядра:!MISSING!
) > "!DEST!\report.txt"

echo.
echo --- итог ---
echo скопировано файлов:        !COPIED!
echo редистрибутивов пропущено: !SKIPPED!
if defined MISSING (
    echo не нашлось из ядра:!MISSING!
) else (
    echo все файлы ядра на месте - этого хватает, чтобы писать чит под CS2
)
echo.
echo папка:  !DEST!
echo отчёт:  !DEST!\report.txt
echo.
echo схемы ^(классы и поля^) лежат в game\csgo\pak01_*.vpk: индексы скопированы,
echo сами оффсеты полей берутся через cs2-dumper или Source2Viewer.
echo.
pause
exit /b 0

:find_game
for %%D in (C D E F G H I J K L M N O P Q R S T U V W X Y Z) do (
    if exist "%%D:\SteamLibrary\steamapps\common\Counter-Strike Global Offensive\game\bin\win64\client.dll" (
        set "ROOT=%%D:\SteamLibrary\steamapps\common\Counter-Strike Global Offensive"
        echo нашёл игру сам: !ROOT!
        exit /b 0
    )
    if exist "%%D:\Program Files (x86)\Steam\steamapps\common\Counter-Strike Global Offensive\game\bin\win64\client.dll" (
        set "ROOT=%%D:\Program Files (x86)\Steam\steamapps\common\Counter-Strike Global Offensive"
        echo нашёл игру сам: !ROOT!
        exit /b 0
    )
    if exist "%%D:\Steam\steamapps\common\Counter-Strike Global Offensive\game\bin\win64\client.dll" (
        set "ROOT=%%D:\Steam\steamapps\common\Counter-Strike Global Offensive"
        echo нашёл игру сам: !ROOT!
        exit /b 0
    )
)
exit /b 0
