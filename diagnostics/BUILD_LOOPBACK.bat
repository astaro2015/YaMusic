@echo off
setlocal
cd /d "%~dp0"
set "GXX=C:\msys64\ucrt64\bin\g++.exe"
if not "%MSYS2_ROOT%"=="" set "GXX=%MSYS2_ROOT%\ucrt64\bin\g++.exe"
if not exist "%GXX%" (
  echo Set MSYS2_ROOT to the MSYS2 installation folder.
  exit /b 1
)
"%GXX%" -std=c++20 -O2 -Wall -Wextra -municode -static -static-libgcc -static-libstdc++ wasapi_capture.cpp -lole32 -o YaMusicLoopback.exe
if errorlevel 1 exit /b 1
echo Built YaMusicLoopback.exe
