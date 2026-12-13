@echo off
setlocal enabledelayedexpansion

if not exist bin mkdir bin

set SRC_LIST=
for /r src %%f in (*.cpp) do (
    set "fname=%%~nxf"
    set "fpath=%%f"
    set "skip=0"

    if /I "!fname!"=="main.cpp" (
        echo !fpath! | findstr /I /C:"\src\main.cpp" >nul
        if errorlevel 1 set "skip=1"
    )
    if /I "!fname!"=="slr_main.cpp" set "skip=1"
    if /I "!fname!"=="codegen_main.cpp" set "skip=1"
    if /I "!fname!"=="assembler_main.cpp" set "skip=1"
    if /I "!fname!"=="linker_main.cpp" set "skip=1"
    echo !fname! | findstr /I /B "test_" >nul
    if not errorlevel 1 set "skip=1"

    if "!skip!"=="0" set SRC_LIST=!SRC_LIST! "%%f"
)

echo Building bin\citu.exe from:
echo !SRC_LIST!
echo.

g++ -std=c++17 -O2 -Isrc/lexer -Isrc/parser -Isrc/semantic -Isrc/codegen -Isrc/assembler -o bin/citu.exe !SRC_LIST!

if errorlevel 1 (
    echo.
    echo *** BUILD FAILED ***
    exit /b 1
) else (
    copy /Y bin\citu.exe bin\citu_compiler.exe >nul
    if errorlevel 1 (
        echo.
        echo *** COMPILER ALIAS COPY FAILED ***
        exit /b 1
    )
    echo.
    g++ -std=c++17 -O2 -Isrc/assembler -o bin/citu_assembler.exe src/assembler/assembler.cpp src/assembler/coff_writer.cpp src/assembler/assembler_main.cpp
    if errorlevel 1 (
        echo.
        echo *** ASSEMBLER BUILD FAILED ***
        exit /b 1
    )

    g++ -std=c++17 -O2 -Isrc/assembler -o bin/citu_linker.exe src/assembler/assembler.cpp src/assembler/coff_writer.cpp src/assembler/coff_linker.cpp src/assembler/pe_writer.cpp src/assembler/linker_main.cpp
    if errorlevel 1 (
        echo.
        echo *** LINKER BUILD FAILED ***
        exit /b 1
    ) else (
        echo.
        echo *** BUILD SUCCEEDED -^> bin\citu.exe, bin\citu_compiler.exe, bin\citu_assembler.exe, and bin\citu_linker.exe ***
    )
)