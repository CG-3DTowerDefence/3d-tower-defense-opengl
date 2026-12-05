@echo off
setlocal EnableExtensions
title Tower Defense - Build and Run
pushd "%~dp0"

set "CONFIG=debug"
set "BUILD_ONLY="
set "TD_ORIGINAL_CODE_PAGE="

:parse_args
if "%~1"=="" goto args_done
if /I "%~1"=="--release" set "CONFIG=release"
if /I "%~1"=="--build-only" set "BUILD_ONLY=1"
shift
goto parse_args
:args_done

rem ----- Locate a prepared vcpkg checkout -----
if defined TD_VCPKG_DIR (
    set "VCPKG_DIR=%TD_VCPKG_DIR%"
    goto :vcpkg_located
)
if exist "%~dp0.tools\vcpkg\vcpkg.exe" (
    set "VCPKG_DIR=%~dp0.tools\vcpkg"
    goto :vcpkg_located
)
if exist "%USERPROFILE%\vcpkg\vcpkg.exe" (
    set "VCPKG_DIR=%USERPROFILE%\vcpkg"
    goto :vcpkg_located
)
set "VCPKG_DIR=%~dp0.tools\vcpkg"

:vcpkg_located

if not exist "%VCPKG_DIR%\vcpkg.exe" goto :vcpkg_missing
if not exist "%VCPKG_DIR%\ports" goto :vcpkg_missing
if not exist "%VCPKG_DIR%\versions" goto :vcpkg_missing
goto :vcpkg_ready

:vcpkg_missing
echo [error] A complete vcpkg checkout was not found at:
echo         "%VCPKG_DIR%"
echo [error] Install vcpkg manually first. See README.md.
echo [error] This script does not download anything.
goto :fail

:vcpkg_ready

rem ----- Locate Visual Studio -----
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [error] vswhere.exe was not found. Install Visual Studio with the C++ workload.
    goto :fail
)

set "VSPATH="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
if not defined VSPATH (
    echo [error] No Visual Studio installation with the C++ tools was found.
    goto :fail
)

call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if errorlevel 1 (
    echo [error] Failed to initialize the Visual Studio x64 build environment.
    goto :fail
)

rem vcvars64.bat points VCPKG_ROOT at Visual Studio's trimmed vcpkg.
rem Override it with our own full checkout after the environment is loaded.
set "VCPKG_ROOT=%VCPKG_DIR%"
rem Port builds use this to call back into the vcpkg tool.
set "VCPKG_COMMAND=%VCPKG_DIR%\vcpkg.exe"

where cl >nul 2>nul
if errorlevel 1 (
    echo [error] cl.exe was not found after loading the Visual Studio environment.
    goto :fail
)
where cmake >nul 2>nul
if errorlevel 1 (
    echo [error] cmake was not found in PATH. Install CMake 3.25 or newer.
    goto :fail
)

rem ----- Configure and build -----
rem Match CMake's localized /showIncludes prefix to the bytes Ninja reads.
for /f "tokens=2 delims=:" %%a in ('chcp') do for /f %%b in ("%%a") do set "TD_ORIGINAL_CODE_PAGE=%%b"
chcp 65001 >nul
set "PRESET=windows-ninja-%CONFIG%"
echo.
echo [build] Configuring "%PRESET%" ...
cmake --preset "%PRESET%"
if errorlevel 1 goto :fail

echo.
echo [build] Building "%PRESET%" ...
cmake --build --preset "%PRESET%"
if errorlevel 1 goto :fail
call :restore_code_page

set "EXE=%~dp0build\%PRESET%\tower_defense.exe"
if not exist "%EXE%" (
    echo [error] Build succeeded but "%EXE%" was not found.
    goto :fail
)

if defined BUILD_ONLY (
    echo.
    echo [done] Build finished: "%EXE%"
    popd
    exit /b 0
)

rem ----- Run -----
echo.
echo [run] Starting "%EXE%"
"%EXE%"
if errorlevel 1 (
    echo.
    echo [error] The game exited with a non-zero code.
    goto :fail
)

echo.
echo [done] The game exited normally.
popd
if not defined TD_NO_PAUSE pause
exit /b 0

:fail
call :restore_code_page
echo.
echo [failed] See the messages above.
popd
if not defined TD_NO_PAUSE pause
exit /b 1

:restore_code_page
if defined TD_ORIGINAL_CODE_PAGE chcp %TD_ORIGINAL_CODE_PAGE% >nul
set "TD_ORIGINAL_CODE_PAGE="
exit /b 0
