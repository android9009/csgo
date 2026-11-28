@echo off
rem ---------------------------------------------------------------------------
rem  Собирает Rust-сервер (server/rust-server) и кладёт рядом с DLL как
rem  nl_server.exe, чтобы локальная сборка давала тот же комплект, что и CI.
rem
rem  Вызывается из neverlose.vcxproj (PostBuild). Если cargo нет или сборка
rem  Rust сломана — не валим сборку DLL: она сама поднимет встроенный HTTP.
rem ---------------------------------------------------------------------------
setlocal

set "ROOT=%~1"
set "OUTDIR=%~2"

if "%ROOT%"=="" goto :nodir
if "%OUTDIR%"=="" goto :nodir

set "CRATE=%ROOT%server\rust-server"

if not exist "%CRATE%\Cargo.toml" (
    echo [nl_server] исходники Rust-сервера не найдены: %CRATE%
    goto :done
)

where cargo >nul 2>nul
if errorlevel 1 (
    echo [nl_server] cargo не найден в PATH - nl_server.exe не собран
    goto :done
)

rem Уже собранный сервер свежее исходников - не пересобираем.
if exist "%OUTDIR%nl_server.exe" (
    if exist "%CRATE%\target\release\neverlose-server.exe" (
        for %%A in ("%OUTDIR%nl_server.exe") do set "BUILT=%%~tA"
        for %%B in ("%CRATE%\target\release\neverlose-server.exe") do set "CARGO=%%~tB"
        if "%BUILT%"=="%CARGO%" goto :copy
    )
)

pushd "%CRATE%"
cargo build --release --locked
set "RC=%ERRORLEVEL%"
popd

if not "%RC%"=="0" (
    echo [nl_server] cargo build завершился с ошибкой %RC% - работаю без внешнего сервера
    goto :done
)

:copy
if not exist "%OUTDIR%" mkdir "%OUTDIR%"
copy /Y "%CRATE%\target\release\neverlose-server.exe" "%OUTDIR%nl_server.exe" >nul
if errorlevel 1 (
    echo [nl_server] не удалось скопировать nl_server.exe в %OUTDIR%
    goto :done
)

echo [nl_server] %OUTDIR%nl_server.exe готов
goto :done

:nodir
echo [nl_server] не переданы пути SolutionDir/OutDir, пропускаю

:done
exit /b 0
