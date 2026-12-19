@echo off
setlocal
set "SRC_DIR=%~dp0"
set "OUT_DIR=%~dp0..\release"
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VS_PATH="
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS_PATH=%%i"
)

if defined VS_PATH (
    if exist "%VS_PATH%\VC\Auxiliary\Build\vcvars32.bat" (
        call "%VS_PATH%\VC\Auxiliary\Build\vcvars32.bat"
    )
) else if exist "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars32.bat" (
    call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars32.bat"
) else (
    echo [ERROR] MSVC x86 vcvars32.bat not found. Please install Visual Studio Build Tools with C++ x86 tools.
    exit /b 1
)

if errorlevel 1 exit /b 1

cl /nologo /O2 /MT /W4 /EHsc /LD "%SRC_DIR%MOSmoothLoop.cpp" /Fo"%SRC_DIR%MOSmoothLoop.obj" /Fe"%OUT_DIR%\MOSmoothLoop.dll" /link /DYNAMICBASE:NO /NOLOGO
if errorlevel 1 exit /b 1

copy /Y "%SRC_DIR%MOSmoothLoop.dll.inj" "%OUT_DIR%\MOSmoothLoop.dll.inj" >nul
copy /Y "%SRC_DIR%MOSmoothLoop.ini" "%OUT_DIR%\MOSmoothLoop.ini" >nul

del /Q "%SRC_DIR%MOSmoothLoop.obj" "%OUT_DIR%\MOSmoothLoop.lib" "%OUT_DIR%\MOSmoothLoop.exp" 2>nul
echo BUILD OK: %OUT_DIR%\MOSmoothLoop.dll
