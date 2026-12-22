@echo off
setlocal
cd /d "%~dp0"
set "MODE=%~1"
if /i "%MODE%"=="Release" goto valid
if /i "%MODE%"=="Debug" goto valid
echo Usage: build.bat Release or build.bat Debug
exit /b 1
:valid
set "VSLANG=1033"
set "MSB="
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "MSB=%%I\MSBuild\Current\Bin\amd64\MSBuild.exe"
if not exist "%MSB%" (
 echo Visual Studio with Desktop development with C++ is required.
 exit /b 2
)
if not defined VULKAN_SDK for /d %%D in ("C:\VulkanSDK\*") do if exist "%%D\Bin\glslc.exe" set "VULKAN_SDK=%%D"
if not exist "%VULKAN_SDK%\Bin\glslc.exe" (
 echo Set VULKAN_SDK to an installed Vulkan SDK with glslc.
 exit /b 3
)
set "TARGET=Build"
if /i "%~2"=="clean" set "TARGET=Rebuild"
"%MSB%" Breakwater.sln /nologo /m /verbosity:minimal /p:Platform=x64 /p:Configuration=%MODE% /t:%TARGET%
if errorlevel 1 (
 echo Breakwater build failed. Review compiler and shader diagnostics above.
 exit /b 4
)
exit /b 0
