@echo off
setlocal enabledelayedexpansion

set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Release"
if /I not "%CONFIG%"=="Release" if /I not "%CONFIG%"=="Debug" (
    echo [ERROR] Invalid build configuration "%CONFIG%". Use "Release" or "Debug".
    exit /b 1
)

set "ROOT_DIR=%~dp0"
if "%ROOT_DIR:~-1%"=="\" set "ROOT_DIR=%ROOT_DIR:~0,-1%"

echo ============================================================================
echo  BREAKWATER Build Script [%CONFIG% ^| x64]
echo ============================================================================

rem Locate Vulkan SDK
if "%VULKAN_SDK%"=="" (
    for /f "delims=" %%D in ('dir /b /ad /o-n "C:\VulkanSDK" 2^>nul') do (
        if "!VULKAN_SDK!"=="" set "VULKAN_SDK=C:\VulkanSDK\%%D"
    )
)
if "%VULKAN_SDK%"=="" (
    echo [ERROR] Vulkan SDK not found. Set the VULKAN_SDK environment variable or install the Vulkan SDK.
    exit /b 1
)

set "GLSLC=%VULKAN_SDK%\Bin\glslc.exe"
if not exist "%GLSLC%" (
    echo [ERROR] glslc.exe not found at "%GLSLC%".
    exit /b 1
)
echo [INFO] Vulkan SDK: %VULKAN_SDK%

rem Locate MSBuild via vswhere (prefer Visual Studio 2026 / latest installed)
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "MSBUILD="
if exist "%VSWHERE%" (
    for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do (
        set "MSBUILD=%%I"
    )
    if "!MSBUILD!"=="" (
        for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -prerelease -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do (
            set "MSBUILD=%%I"
        )
    )
)
if "!MSBUILD!"=="" (
    echo [ERROR] MSBuild.exe not found. Ensure Visual Studio 2026 with C++ Desktop Development is installed.
    exit /b 1
)
echo [INFO] MSBuild:    !MSBUILD!

rem Ensure output shader directory exists
set "BIN_DIR=%ROOT_DIR%\bin\x64\%CONFIG%"
set "SPV_DIR=%BIN_DIR%\shaders"
if not exist "%SPV_DIR%" mkdir "%SPV_DIR%"

rem Compile all GLSL shaders to SPIR-V
echo [INFO] Compiling GLSL shaders to SPIR-V...
set "SHADER_ERR=0"
for %%F in ("%ROOT_DIR%\shaders\*.vert" "%ROOT_DIR%\shaders\*.frag" "%ROOT_DIR%\shaders\*.comp") do (
    if exist "%%~fF" (
        echo   Compiling %%~nxF
        "%GLSLC%" --target-env=vulkan1.3 -O "%%~fF" -o "%SPV_DIR%\%%~nxF.spv"
        if errorlevel 1 (
            echo [ERROR] Shader compilation failed for %%~nxF
            set "SHADER_ERR=1"
        )
    )
)
if not "!SHADER_ERR!"=="0" (
    echo [ERROR] One or more shaders failed to compile.
    exit /b 1
)

rem Build Visual Studio solution with MSBuild
echo [INFO] Building Breakwater.sln (%CONFIG% ^| x64)...
"!MSBUILD!" "%ROOT_DIR%\Breakwater.sln" /m /t:Build /p:Configuration=%CONFIG% /p:Platform=x64 /p:VULKAN_SDK="%VULKAN_SDK%" /nologo /v:minimal
if errorlevel 1 (
    echo [ERROR] MSBuild failed for configuration %CONFIG% x64.
    exit /b 1
)

echo ============================================================================
echo  BUILD SUCCEEDED: "%BIN_DIR%\Breakwater.exe"
echo ============================================================================
exit /b 0
