@echo off
rem BREAKWATER - builds the shaders and the Visual Studio solution with MSBuild.
rem Usage: build.bat [Release or Debug]     (default: Release)
rem Runs from a standard command prompt; a developer command prompt is not required.
rem Results: bin\x64\<configuration>\breakwater.exe, breakwater_tests.exe and shaders\*.spv
rem Logs:    build\logs\msbuild_<configuration>.log and build\logs\build_summary_<configuration>.txt
setlocal EnableExtensions DisableDelayedExpansion

for %%I in ("%~dp0.") do set "BW_ROOT=%%~fI"
set "BW_CONFIG=%~1"
if "%BW_CONFIG%"=="" set "BW_CONFIG=Release"
if /I "%BW_CONFIG%"=="Release" set "BW_CONFIG=Release"
if /I "%BW_CONFIG%"=="Debug" set "BW_CONFIG=Debug"
if not "%BW_CONFIG%"=="Release" if not "%BW_CONFIG%"=="Debug" (
    echo ERROR: Unknown configuration "%~1". Usage: build.bat [Release^|Debug]
    exit /b 2
)

rem Ask the build tools for English messages whatever language packs are installed.
set "VSLANG=1033"
set "DOTNET_CLI_UI_LANGUAGE=en-US"

set "BW_OUTDIR=%BW_ROOT%\bin\x64\%BW_CONFIG%"
set "BW_LOGDIR=%BW_ROOT%\build\logs"
set "BW_SUMMARY=%BW_LOGDIR%\build_summary_%BW_CONFIG%.txt"
set "BW_MSBUILD_LOG=%BW_LOGDIR%\msbuild_%BW_CONFIG%.log"
if not exist "%BW_LOGDIR%\" mkdir "%BW_LOGDIR%"
if not exist "%BW_LOGDIR%\" (
    echo ERROR: The log folder could not be created: "%BW_LOGDIR%"
    exit /b 2
)
> "%BW_SUMMARY%" echo BREAKWATER build summary
>> "%BW_SUMMARY%" echo Configuration: %BW_CONFIG% x64
>> "%BW_SUMMARY%" echo Project folder: "%BW_ROOT%"

echo BREAKWATER build - configuration %BW_CONFIG% x64
echo Project folder: "%BW_ROOT%"

rem ---- Visual Studio and MSBuild ---------------------------------------------------------------
set "BW_MSBUILD="
set "BW_VSNAME=unknown"
set "BW_VSVERSION=unknown"
set "BW_VSWHERE_DIR=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
if not exist "%BW_VSWHERE_DIR%\vswhere.exe" set "BW_VSWHERE_DIR=%ProgramFiles%\Microsoft Visual Studio\Installer"
if exist "%BW_VSWHERE_DIR%\vswhere.exe" call :locate_with_installer
if not defined BW_MSBUILD call :locate_in_default_folders
if not defined BW_MSBUILD (
    set "BW_FAILURE=MSBuild was not found. Install Visual Studio 2026 with the Desktop development with C++ workload."
    set "BW_CODE=3"
    goto :failed
)
if not exist "%BW_MSBUILD%" (
    set "BW_FAILURE=The MSBuild path reported by the Visual Studio installer does not exist."
    set "BW_CODE=3"
    goto :failed
)
echo Visual Studio: %BW_VSNAME% %BW_VSVERSION%
echo MSBuild: "%BW_MSBUILD%"
>> "%BW_SUMMARY%" echo Visual Studio: %BW_VSNAME% %BW_VSVERSION%
>> "%BW_SUMMARY%" echo MSBuild: "%BW_MSBUILD%"

rem ---- Vulkan SDK ------------------------------------------------------------------------------
if defined VULKAN_SDK if not exist "%VULKAN_SDK%\Include\vulkan\vulkan.h" (
    echo WARNING: VULKAN_SDK is set to "%VULKAN_SDK%" but the Vulkan headers are not there. Searching the default location.
    set "VULKAN_SDK="
)
if not defined VULKAN_SDK call :locate_vulkan_sdk
if not defined VULKAN_SDK (
    set "BW_FAILURE=The Vulkan SDK was not found. Install the Vulkan SDK or set the VULKAN_SDK environment variable to its folder."
    set "BW_CODE=4"
    goto :failed
)
if not exist "%VULKAN_SDK%\Lib\vulkan-1.lib" (
    set "BW_FAILURE=The Vulkan loader import library vulkan-1.lib is missing from the Vulkan SDK Lib folder."
    set "BW_CODE=4"
    goto :failed
)
if not exist "%VULKAN_SDK%\Bin\glslc.exe" (
    set "BW_FAILURE=The shader compiler glslc.exe is missing from the Vulkan SDK Bin folder."
    set "BW_CODE=4"
    goto :failed
)
echo Vulkan SDK: "%VULKAN_SDK%"
>> "%BW_SUMMARY%" echo Vulkan SDK: "%VULKAN_SDK%"

rem ---- Shaders ---------------------------------------------------------------------------------
echo Compiling shaders ...
call "%BW_ROOT%\tools\compile_shaders.bat" "%BW_OUTDIR%\shaders"
if errorlevel 1 (
    set "BW_FAILURE=Shader compilation failed. The compiler messages are shown above."
    set "BW_CODE=5"
    goto :failed
)

rem ---- Solution --------------------------------------------------------------------------------
echo Building BREAKWATER.sln ...
"%BW_MSBUILD%" "%BW_ROOT%\BREAKWATER.sln" -nologo -m -nodeReuse:false -verbosity:minimal -p:Configuration=%BW_CONFIG% -p:Platform=x64 -p:BwSkipShaders=true "-flp:LogFile=%BW_MSBUILD_LOG%;Verbosity=normal;Encoding=UTF-8"
if errorlevel 1 (
    set "BW_FAILURE=MSBuild reported errors. The full log is build\logs\msbuild_%BW_CONFIG%.log."
    set "BW_CODE=6"
    goto :failed
)
if not exist "%BW_OUTDIR%\breakwater.exe" (
    set "BW_FAILURE=MSBuild finished but bin\x64\%BW_CONFIG%\breakwater.exe was not produced."
    set "BW_CODE=7"
    goto :failed
)
if not exist "%BW_OUTDIR%\breakwater_tests.exe" (
    set "BW_FAILURE=MSBuild finished but bin\x64\%BW_CONFIG%\breakwater_tests.exe was not produced."
    set "BW_CODE=7"
    goto :failed
)
if exist "%BW_LOGDIR%\toolchain_%BW_CONFIG%.txt" type "%BW_LOGDIR%\toolchain_%BW_CONFIG%.txt" >> "%BW_SUMMARY%"
>> "%BW_SUMMARY%" echo Result: SUCCESS
echo Build succeeded: "%BW_OUTDIR%\breakwater.exe"
exit /b 0

:failed
echo ERROR: %BW_FAILURE%
>> "%BW_SUMMARY%" echo Result: FAILED with exit code %BW_CODE%
>> "%BW_SUMMARY%" echo Reason: %BW_FAILURE%
exit /b %BW_CODE%

rem ---- Subroutines -----------------------------------------------------------------------------
:locate_with_installer
rem The installer folder is put on the search path so that vswhere runs without a quoted path.
set "PATH=%BW_VSWHERE_DIR%;%PATH%"
rem Visual Studio 2026 is product version 18. A released version is preferred to a preview.
call :query_installer -version 18.0
if not defined BW_MSBUILD call :query_installer -version 18.0 -prerelease
if defined BW_MSBUILD exit /b 0
call :query_installer
if not defined BW_MSBUILD call :query_installer -prerelease
if defined BW_MSBUILD echo WARNING: Visual Studio 2026 was not found; using the newest installed Visual Studio instead.
exit /b 0

:query_installer
rem The arguments of this subroutine are additional vswhere filters.
for /f "usebackq delims=" %%I in (`vswhere.exe -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 %* -find MSBuild\**\Bin\MSBuild.exe`) do if not defined BW_MSBUILD set "BW_MSBUILD=%%I"
if not defined BW_MSBUILD exit /b 0
for /f "usebackq delims=" %%I in (`vswhere.exe -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 %* -property displayName`) do set "BW_VSNAME=%%I"
for /f "usebackq delims=" %%I in (`vswhere.exe -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 %* -property catalog_productDisplayVersion`) do set "BW_VSVERSION=%%I"
exit /b 0

:locate_in_default_folders
for %%E in (Enterprise Professional Community BuildTools) do call :try_msbuild "%ProgramFiles%\Microsoft Visual Studio\18\%%E\MSBuild\Current\Bin\MSBuild.exe"
exit /b 0

:try_msbuild
if not defined BW_MSBUILD if exist "%~1" set "BW_MSBUILD=%~1"
exit /b 0

:locate_vulkan_sdk
if not exist "%SystemDrive%\VulkanSDK\" exit /b 0
for /f "delims=" %%D in ('dir /b /ad /o:n "%SystemDrive%\VulkanSDK" 2^>nul') do call :try_vulkan_sdk "%SystemDrive%\VulkanSDK\%%D"
exit /b 0

:try_vulkan_sdk
if exist "%~1\Include\vulkan\vulkan.h" set "VULKAN_SDK=%~1"
exit /b 0
