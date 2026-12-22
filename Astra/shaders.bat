@echo off
setlocal
cd /d "%~dp0"
set "DST=bin\x64\%~1"
if not exist "%DST%" mkdir "%DST%"
for %%F in (shaders\*.vert shaders\*.frag) do (
 "%VULKAN_SDK%\Bin\glslc.exe" --target-env=vulkan1.3 -O "%%F" -o "%DST%\%%~nxF.spv"
 if errorlevel 1 exit /b 1
)
exit /b 0
