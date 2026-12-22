@echo off
rem BREAKWATER - compiles every entry of shaders\shaders.list from GLSL to SPIR-V with glslc.
rem Usage: tools\compile_shaders.bat "<output directory>"
rem Each line of shaders.list holds: source file, output name, optional compiler defines.
setlocal EnableExtensions DisableDelayedExpansion

for %%I in ("%~dp0..") do set "BW_ROOT=%%~fI"
set "BW_OUT=%~1"
if "%BW_OUT%"=="" (
    echo ERROR: compile_shaders.bat needs the output directory as its argument.
    exit /b 2
)

set "BW_GLSLC="
if defined VULKAN_SDK if exist "%VULKAN_SDK%\Bin\glslc.exe" set "BW_GLSLC=%VULKAN_SDK%\Bin\glslc.exe"
if not defined BW_GLSLC call :find_in_default_location
if not defined BW_GLSLC call :find_on_path
if not defined BW_GLSLC (
    echo ERROR: glslc.exe was not found. Install the Vulkan SDK or set the VULKAN_SDK environment variable to its folder.
    exit /b 3
)

if not exist "%BW_OUT%\" mkdir "%BW_OUT%"
if not exist "%BW_OUT%\" (
    echo ERROR: The shader output directory could not be created: "%BW_OUT%"
    exit /b 4
)
if not exist "%BW_ROOT%\shaders\shaders.list" (
    echo ERROR: The shader list is missing: "%BW_ROOT%\shaders\shaders.list"
    exit /b 5
)

set /a BW_COUNT=0
set /a BW_FAILED=0
for /f "usebackq eol=# tokens=1,2,*" %%A in ("%BW_ROOT%\shaders\shaders.list") do call :compile_one "%%A" "%%B" "%%C"

if not "%BW_FAILED%"=="0" (
    echo ERROR: %BW_FAILED% shader^(s^) failed to compile.
    exit /b 6
)
echo Shaders: %BW_COUNT% SPIR-V modules written to "%BW_OUT%".
exit /b 0

:compile_one
rem %1 source file, %2 output name, %3 optional defines (quoted, possibly empty)
"%BW_GLSLC%" -I "%BW_ROOT%\shaders" %~3 "%BW_ROOT%\shaders\%~1" -o "%BW_OUT%\%~2.spv"
if errorlevel 1 (
    echo ERROR: Shader compilation failed for %~1 ^(output %~2.spv^).
    set /a BW_FAILED+=1
) else (
    set /a BW_COUNT+=1
)
exit /b 0

:find_in_default_location
if not exist "%SystemDrive%\VulkanSDK\" exit /b 0
for /f "delims=" %%D in ('dir /b /ad /o:n "%SystemDrive%\VulkanSDK" 2^>nul') do (
    if exist "%SystemDrive%\VulkanSDK\%%D\Bin\glslc.exe" set "BW_GLSLC=%SystemDrive%\VulkanSDK\%%D\Bin\glslc.exe"
)
exit /b 0

:find_on_path
for /f "delims=" %%P in ('where glslc.exe 2^>nul') do (
    if not defined BW_GLSLC set "BW_GLSLC=%%P"
)
exit /b 0
