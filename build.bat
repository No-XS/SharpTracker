@echo off
set PATH=C:\msys64\mingw64\bin;C:\msys64\usr\bin;%PATH%
mingw32-make -j4
if errorlevel 1 (
    echo Build failed!
    pause
    exit /b 1
)
echo Build succeeded: SharpTracker64.exe
