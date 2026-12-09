@echo off
setlocal enabledelayedexpansion
rem ===== PsMC build script (MSVC x64) =====
set "VROOT="
for %%D in ("D:\Program Files\Microsoft Visual Studio" "C:\Program Files\Microsoft Visual Studio" "C:\Program Files (x86)\Microsoft Visual Studio") do (
  if exist %%D (
    for /d %%V in ("%%~D\*") do (
      if exist "%%~V\VC\Auxiliary\Build\vcvars64.bat" set "VROOT=%%~V"
      for /d %%E in ("%%~V\*") do (
        if exist "%%~E\VC\Auxiliary\Build\vcvars64.bat" set "VROOT=%%~E"
      )
    )
  )
)

set "MSVC="
for /d %%M in ("!VROOT!\VC\Tools\MSVC\*") do set "MSVC=%%~M"
set "SDKINC="
for /d %%S in ("C:\Program Files (x86)\Windows Kits\10\Include\*") do set "SDKINC=%%~S"
for %%S in ("!SDKINC!") do set "SDKVER=%%~nxS"
set "SDKLIB=C:\Program Files (x86)\Windows Kits\10\Lib\!SDKVER!"

if defined VROOT call "!VROOT!\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1

set "INCLUDE=!MSVC!\include;!SDKINC!\ucrt;!SDKINC!\um;!SDKINC!\shared;!SDKINC!\winrt;!INCLUDE!"
set "LIB=!MSVC!\lib\x64;!SDKLIB!\ucrt\x64;!SDKLIB!\um\x64;!LIB!"
set "PATH=!MSVC!\bin\Hostx64\x64;!PATH!"

if not exist build mkdir build

cl /nologo /std:c++17 /EHsc /O2 /MT /W3 /utf-8 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 ^
  /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS ^
  src\util.cpp src\json.cpp src\zip.cpp src\net.cpp src\auth.cpp src\mc.cpp src\modrinth.cpp src\ui.cpp src\app.cpp ^
  /Fo:build\ /Fe:build\PsMC.exe ^
  /link /SUBSYSTEM:WINDOWS /INCREMENTAL:NO ^
  user32.lib gdi32.lib shell32.lib shlwapi.lib ole32.lib oleaut32.lib uuid.lib ^
  d2d1.lib d3d11.lib dxgi.lib dwrite.lib winhttp.lib windowscodecs.lib dwmapi.lib comdlg32.lib

if errorlevel 1 (
  echo.
  echo [FAILED] build failed
  exit /b 1
)
echo.
echo [OK] build\PsMC.exe
