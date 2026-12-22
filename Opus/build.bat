@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem BREAKWATER build script. Usage: build.bat [Release|Debug] [clean]
rem Finds Visual Studio, MSBuild and the Vulkan SDK without a developer prompt.

set "ROOT=%~dp0"
set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Release"
if /I "%CONFIG%"=="Release" set "CONFIG=Release" & goto :config_ok
if /I "%CONFIG%"=="Debug" set "CONFIG=Debug" & goto :config_ok
echo ERROR: Unknown configuration "%CONFIG%". Use "build.bat Release" or "build.bat Debug".
exit /b 2
:config_ok
set "TARGET=Build"
if /I "%~2"=="clean" set "TARGET=Rebuild"

rem Compiler and build tool messages in English when the language resources are installed
set "VSLANG=1033"
set "PreferredUILang=en-US"
set "DOTNET_CLI_UI_LANGUAGE=en"

if not defined VULKAN_SDK (
    echo ERROR: The VULKAN_SDK environment variable is not set.
    echo        Install the Vulkan SDK 1.3 or newer and open a new command prompt.
    exit /b 3
)
if not exist "%VULKAN_SDK%\Bin\glslc.exe" (
    echo ERROR: glslc.exe was not found in "%VULKAN_SDK%\Bin".
    echo        Repair the Vulkan SDK installation or correct VULKAN_SDK.
    exit /b 3
)
if not exist "%VULKAN_SDK%\Include\vulkan\vulkan.h" (
    echo ERROR: The Vulkan headers were not found in "%VULKAN_SDK%\Include".
    exit /b 3
)

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" set "VSWHERE=%ProgramFiles%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo ERROR: vswhere.exe was not found. Install Visual Studio 2026 with the "Desktop development with C++" workload.
    exit /b 4
)
set "VSROOT="
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT (
    echo ERROR: No Visual Studio installation with the x64 C++ tools was found.
    echo        Add the "Desktop development with C++" workload in the Visual Studio Installer.
    exit /b 4
)
set "MSBUILD=%VSROOT%\MSBuild\Current\Bin\amd64\MSBuild.exe"
if not exist "%MSBUILD%" set "MSBUILD=%VSROOT%\MSBuild\Current\Bin\MSBuild.exe"
if not exist "%MSBUILD%" (
    echo ERROR: MSBuild.exe was not found below "%VSROOT%".
    exit /b 4
)

echo Visual Studio : %VSROOT%
echo Vulkan SDK    : %VULKAN_SDK%
echo Configuration : %CONFIG% x64
"%MSBUILD%" "%ROOT%Breakwater.sln" /nologo /m /t:%TARGET% /p:Configuration=%CONFIG% /p:Platform=x64 /p:PreferredUILang=en-US /v:minimal /clp:Summary
set "CODE=%ERRORLEVEL%"
if not "%CODE%"=="0" (
    echo.
    echo BUILD FAILED with MSBuild exit code %CODE%. The first message marked "error" above names the file and line.
    exit /b 1
)
if not exist "%ROOT%bin\x64\%CONFIG%\Breakwater.exe" (
    echo BUILD FAILED: "%ROOT%bin\x64\%CONFIG%\Breakwater.exe" was not produced.
    exit /b 1
)
echo.
echo BUILD SUCCEEDED: "%ROOT%bin\x64\%CONFIG%\Breakwater.exe"
exit /b 0
