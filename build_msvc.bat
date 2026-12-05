@echo off
setlocal
cd /d "%~dp0"

REM --- Locate AIMP SDK C++ headers ---
set "SDK_CPP="
if defined AIMP_SDK (
    if exist "%AIMP_SDK%\Sources\Cpp\apiPlugin.h" set "SDK_CPP=%AIMP_SDK%\Sources\Cpp"
    if not defined SDK_CPP if exist "%AIMP_SDK%\apiPlugin.h" set "SDK_CPP=%AIMP_SDK%"
)
if not defined SDK_CPP if exist "SDK\Sources\Cpp\apiPlugin.h" set "SDK_CPP=SDK\Sources\Cpp"
if not defined SDK_CPP if exist "..\SDK\Sources\Cpp\apiPlugin.h" set "SDK_CPP=..\SDK\Sources\Cpp"
if not defined SDK_CPP (
    echo [ERROR] AIMP SDK C++ headers ^(apiPlugin.h^) not found.
    echo         Download AIMP SDK from https://www.aimp.ru/ and place it in .\SDK or ..\SDK,
    echo         or set the AIMP_SDK environment variable to the SDK root directory.
    exit /b 1
)

REM --- Locate Visual Studio Build Tools ---
set "VS_ROOT="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS_ROOT=%%i"
)
if not defined VS_ROOT if exist "C:\Program Files\Microsoft Visual Studio\18\Community" set "VS_ROOT=C:\Program Files\Microsoft Visual Studio\18\Community"
if not defined VS_ROOT if exist "C:\Program Files\Microsoft Visual Studio\2022\Community" set "VS_ROOT=C:\Program Files\Microsoft Visual Studio\2022\Community"

set "VCVARS64=%VS_ROOT%\VC\Auxiliary\Build\vcvars64.bat"
set "VCVARS32=%VS_ROOT%\VC\Auxiliary\Build\vcvars32.bat"

if not exist "%VCVARS64%" (
    echo [ERROR] vcvars64.bat not found ^(looked under "%VS_ROOT%"^).
    exit /b 1
)
if not exist "%VCVARS32%" (
    echo [ERROR] vcvars32.bat not found ^(looked under "%VS_ROOT%"^).
    exit /b 1
)

if not exist build\x64 mkdir build\x64
if not exist build\x86 mkdir build\x86

set "SRCS=PlayCountPlugin.cpp PlayCountDatabase.cpp PlayCountDialog.cpp PlayCountOptionsFrame.cpp HeatmapRenderer.cpp LierTagsClient.cpp"
set "CFLAGS=/nologo /O2 /MT /std:c++20 /W3 /wd4828 /EHsc /utf-8 /D_UNICODE /DUNICODE /D_CRT_SECURE_NO_WARNINGS /I"%SDK_CPP%""
set "LIBS=ole32.lib uuid.lib comctl32.lib oleaut32.lib gdi32.lib gdiplus.lib user32.lib comdlg32.lib shell32.lib winhttp.lib"

echo === Building x64 (SDK: %SDK_CPP%) ===
setlocal
call "%VCVARS64%" >nul 2>&1
if errorlevel 1 (
    echo [ERROR] Failed to initialize x64 MSVC environment.
    exit /b 1
)
rc /nologo /fo build\x64\PlayCountPlugin.res PlayCountPlugin.rc
if errorlevel 1 exit /b 1
cl %CFLAGS% /Fobuild\x64\ %SRCS% /link /DLL /DEF:PlayCountPlugin.def build\x64\PlayCountPlugin.res /OUT:PlayCountPlugin.dll /IMPLIB:build\x64\PlayCountPlugin.lib /MANIFEST:EMBED %LIBS%
if errorlevel 1 exit /b 1
copy /y PlayCountPlugin.dll build\x64\PlayCountPlugin.dll >nul
if errorlevel 1 exit /b 1
endlocal

echo === Building x86 ===
setlocal
call "%VCVARS32%" >nul 2>&1
if errorlevel 1 (
    echo [ERROR] Failed to initialize x86 MSVC environment.
    exit /b 1
)
rc /nologo /fo build\x86\PlayCountPlugin.res PlayCountPlugin.rc
if errorlevel 1 exit /b 1
cl %CFLAGS% /Fobuild\x86\ %SRCS% /link /DLL /DEF:PlayCountPlugin.def build\x86\PlayCountPlugin.res /OUT:build\x86\PlayCountPlugin.dll /IMPLIB:build\x86\PlayCountPlugin.lib /MANIFEST:EMBED %LIBS%
if errorlevel 1 exit /b 1
endlocal

echo === Packaging PlayCountPlugin.aimppack ===
powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$ErrorActionPreference = 'Stop';" ^
  "Add-Type -AssemblyName System.IO.Compression;" ^
  "Add-Type -AssemblyName System.IO.Compression.FileSystem;" ^
  "$root = (Get-Location).Path;" ^
  "$pack = Join-Path $root 'PlayCountPlugin.aimppack';" ^
  "if (Test-Path $pack) { Remove-Item -Force $pack };" ^
  "$zip = [System.IO.Compression.ZipFile]::Open($pack, [System.IO.Compression.ZipArchiveMode]::Create);" ^
  "try {" ^
  "  [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Join-Path $root 'build\x86\PlayCountPlugin.dll'), 'PlayCountPlugin/PlayCountPlugin.dll', [System.IO.Compression.CompressionLevel]::Optimal) | Out-Null;" ^
  "  [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Join-Path $root 'build\x64\PlayCountPlugin.dll'), 'PlayCountPlugin/x64/PlayCountPlugin.dll', [System.IO.Compression.CompressionLevel]::Optimal) | Out-Null;" ^
  "} finally { $zip.Dispose() }"
if errorlevel 1 exit /b 1

echo === Build complete ===
echo   x64 DLL : PlayCountPlugin.dll (and build\x64\PlayCountPlugin.dll)
echo   x86 DLL : build\x86\PlayCountPlugin.dll
echo   Package : PlayCountPlugin.aimppack
