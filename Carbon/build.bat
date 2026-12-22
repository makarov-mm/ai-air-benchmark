@echo off
setlocal EnableExtensions EnableDelayedExpansion

set "ROOT_DIR=%~dp0"
set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Release"

if /I not "%CONFIG%"=="Release" if /I not "%CONFIG%"=="Debug" (
    echo [BUILD ERROR] Invalid configuration "%CONFIG%". Expected "Release" or "Debug".
    exit /b 1
)

if /I "%CONFIG%"=="release" set "CONFIG=Release"
if /I "%CONFIG%"=="debug" set "CONFIG=Debug"

echo [BREAKWATER] Starting %CONFIG% x64 build...

rem --- Locate MSBuild (parenthesis-safe for ProgramFiles(x86) and paths with spaces) ---
set "MSBUILD_EXE="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :FallbackMsbuild

set "TMP_VSWHERE=%TEMP%\breakwater_vswhere_%RANDOM%.txt"
"%VSWHERE%" -version "[18.0,19.0)" -products * -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" > "%TMP_VSWHERE%" 2>nul
for /f "usebackq delims=" %%I in ("%TMP_VSWHERE%") do (
    if exist "%%~I" set "MSBUILD_EXE=%%~I"
)
if not "%MSBUILD_EXE%"=="" (
    del /q "%TMP_VSWHERE%" >nul 2>nul
    goto :FoundMsbuild
)

"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" > "%TMP_VSWHERE%" 2>nul
for /f "usebackq delims=" %%I in ("%TMP_VSWHERE%") do (
    if exist "%%~I" set "MSBUILD_EXE=%%~I"
)
del /q "%TMP_VSWHERE%" >nul 2>nul
if not "%MSBUILD_EXE%"=="" goto :FoundMsbuild

:FallbackMsbuild
if exist "%ProgramFiles%\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" (
    set "MSBUILD_EXE=%ProgramFiles%\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe"
)
:FoundMsbuild
if "%MSBUILD_EXE%"=="" (
    echo [BUILD ERROR] Could not locate Visual Studio MSBuild.exe. Ensure Visual Studio 2026 with C++ workload is installed.
    exit /b 2
)
echo [BREAKWATER] Using MSBuild: "%MSBUILD_EXE%"

rem --- Locate VULKAN_SDK ---
if not "%VULKAN_SDK%"=="" (
    if not exist "%VULKAN_SDK%\Include\vulkan\vulkan.h" set "VULKAN_SDK="
)
if "%VULKAN_SDK%"=="" (
    if exist "C:\VulkanSDK" (
        for /f "delims=" %%D in ('dir /b /ad /o-n "C:\VulkanSDK"') do (
            if "!VULKAN_SDK!"=="" (
                if exist "C:\VulkanSDK\%%D\Include\vulkan\vulkan.h" (
                    set "VULKAN_SDK=C:\VulkanSDK\%%D"
                )
            )
        )
    )
)
if "%VULKAN_SDK%"=="" (
    echo [BUILD ERROR] VULKAN_SDK was not found. Install the LunarG Vulkan SDK and set VULKAN_SDK.
    exit /b 3
)
echo [BREAKWATER] Using VULKAN_SDK: "%VULKAN_SDK%"

set "GLSLC=%VULKAN_SDK%\Bin\glslc.exe"
set "GLSLANG=%VULKAN_SDK%\Bin\glslangValidator.exe"
if not exist "%GLSLC%" if not exist "%GLSLANG%" (
    echo [BUILD ERROR] Neither glslc.exe nor glslangValidator.exe was found inside "%VULKAN_SDK%\Bin".
    exit /b 4
)

rem --- Compile GLSL shaders to SPIR-V ---
set "SHADER_SRC=%ROOT_DIR%shaders"
set "SHADER_OUT=%ROOT_DIR%bin\x64\%CONFIG%\shaders"
if not exist "%SHADER_OUT%" mkdir "%SHADER_OUT%"
if errorlevel 1 (
    echo [BUILD ERROR] Failed to create shader output directory "%SHADER_OUT%".
    exit /b 5
)

set /a SHADER_COUNT=0
if exist "%SHADER_SRC%" (
    for %%F in ("%SHADER_SRC%\*.vert" "%SHADER_SRC%\*.frag" "%SHADER_SRC%\*.comp") do (
        if exist "%%~fF" (
            set /a SHADER_COUNT+=1
            echo [SHADER] Compiling %%~nxF...
            if exist "%GLSLC%" (
                "%GLSLC%" --target-env=vulkan1.3 -O "%%~fF" -o "%SHADER_OUT%\%%~nxF.spv"
            ) else (
                "%GLSLANG%" --target-env vulkan1.3 -V "%%~fF" -o "%SHADER_OUT%\%%~nxF.spv"
            )
            if errorlevel 1 (
                echo [BUILD ERROR] Failed to compile shader "%%~nxF". Check GLSL syntax and Vulkan 1.3 compatibility.
                exit /b 6
            )
        )
    )
)
echo [BREAKWATER] Compiled %SHADER_COUNT% shader(s) to "%SHADER_OUT%".

rem --- Build Solution with MSBuild ---
"%MSBUILD_EXE%" "%ROOT_DIR%Breakwater.sln" /p:Configuration=%CONFIG% /p:Platform=x64 /m /nologo /v:minimal
if errorlevel 1 (
    echo [BUILD ERROR] MSBuild failed for configuration %CONFIG% x64.
    exit /b 7
)

if not exist "%ROOT_DIR%bin\x64\%CONFIG%\Breakwater.exe" (
    echo [BUILD ERROR] Expected executable "%ROOT_DIR%bin\x64\%CONFIG%\Breakwater.exe" was not produced.
    exit /b 8
)

echo [BREAKWATER] %CONFIG% x64 build succeeded: "%ROOT_DIR%bin\x64\%CONFIG%\Breakwater.exe"
exit /b 0
