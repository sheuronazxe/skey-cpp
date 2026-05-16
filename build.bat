@echo off
setlocal enabledelayedexpansion

echo ========================================
echo   Skey C++ Build Script
echo ========================================
echo.

REM Add custom tool paths here if needed, e.g.:
REM set PATH=C:\path\to\cmake\bin;C:\path\to\mingw64\bin;%PATH%

where cmake >nul 2>nul
if %errorlevel% neq 0 (
    echo Error: cmake not found
    pause
    exit /b 1
)

g++ --version >nul 2>nul
if %errorlevel% equ 0 (
    set GENERATOR="MinGW Makefiles"
) else (
    where cl >nul 2>nul
    if %errorlevel% equ 0 (
        set GENERATOR="Visual Studio 17 2022"
    ) else (
        echo Error: No compiler found
        pause
        exit /b 1
    )
)

echo Building...
echo.

if not exist build mkdir build
cd /d build

if %GENERATOR%=="MinGW Makefiles" (
    cmake .. -G %GENERATOR% -DCMAKE_BUILD_TYPE=Release
) else (
    cmake .. -G %GENERATOR%
)
if %errorlevel% neq 0 (
    echo CMake failed
    pause
    exit /b 1
)

cmake --build . --config Release
if %errorlevel% neq 0 (
    echo Build failed
    pause
    exit /b 1
)

echo.
echo ========================================
echo   Build successful!
echo ========================================
echo.
echo Usage: skey.exe audio.mp3
echo.

cd ..
pause