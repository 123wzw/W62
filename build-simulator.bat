@echo off
echo ========================================
echo   Building RISC-V Simulator (Windows)
echo ========================================
echo.

cd simulator

if not exist build (
    mkdir build
    echo Created build directory
)

cd build

echo.
echo Configuring CMake...
cmake .. -G "Visual Studio 17 2022" -A x64
if errorlevel 1 (
    echo.
    echo CMake configuration failed!
    echo Trying Visual Studio 16 2019...
    cmake .. -G "Visual Studio 16 2019" -A x64
    if errorlevel 1 (
        echo.
        echo CMake configuration failed!
        echo Please ensure Visual Studio and CMake are installed.
        pause
        exit /b 1
    )
)

echo.
echo Building Release version...
cmake --build . --config Release
if errorlevel 1 (
    echo.
    echo Build failed!
    pause
    exit /b 1
)

echo.
echo ========================================
echo   Build completed successfully!
echo   Output: simulator\build\Release\riscv-simulator.exe
echo ========================================
echo.

copy /Y Release\riscv-simulator.exe riscv-simulator.exe >nul

cd ..\..
echo You can now run: npm start
pause
