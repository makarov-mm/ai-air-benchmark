@echo off
setlocal EnableExtensions
cd /d "%~dp0"
set "LOG=%~dp0probe_log.txt"
echo PROBE START > "%LOG%"
echo VULKAN_SDK=%VULKAN_SDK%>> "%LOG%"
echo VK_SDK_PATH=%VK_SDK_PATH%>> "%LOG%"
echo --- where glslc >> "%LOG%"
where glslc >> "%LOG%" 2>&1
where glslangValidator >> "%LOG%" 2>&1
if defined VULKAN_SDK "%VULKAN_SDK%\Bin\glslc.exe" --version >> "%LOG%" 2>&1
echo --- sdk dirs >> "%LOG%"
dir /b "%USERPROFILE%\VulkanSDK\Releases" >> "%LOG%" 2>&1
dir /b "C:\VulkanSDK" >> "%LOG%" 2>&1
if defined VULKAN_SDK dir /b "%VULKAN_SDK%" >> "%LOG%" 2>&1
if defined VULKAN_SDK dir /b "%VULKAN_SDK%\Lib\vulkan-1.lib" >> "%LOG%" 2>&1
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
echo --- vswhere >> "%LOG%"
"%VSWHERE%" -all -prerelease -products * -property installationPath >> "%LOG%" 2>&1
"%VSWHERE%" -all -prerelease -products * -property installationVersion >> "%LOG%" 2>&1
"%VSWHERE%" -all -prerelease -products * -property productLineVersion >> "%LOG%" 2>&1
echo --- msbuild >> "%LOG%"
"%VSWHERE%" -all -prerelease -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe >> "%LOG%" 2>&1
echo --- latest >> "%LOG%"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -prerelease -products * -property installationPath`) do set "VSI=%%i"
echo VSI=%VSI%>> "%LOG%"
dir /b "%VSI%\VC\Tools\MSVC" >> "%LOG%" 2>&1
dir /b /s "%VSI%\MSBuild\Microsoft\VC\*Toolset.props" >> "%LOG%" 2>&1
dir /b "%VSI%\MSBuild\Microsoft\VC" >> "%LOG%" 2>&1
echo --- winsdk >> "%LOG%"
dir /b "%ProgramFiles(x86)%\Windows Kits\10\Include" >> "%LOG%" 2>&1
echo --- hw >> "%LOG%"
powershell -NoProfile -Command "Get-CimInstance Win32_VideoController | ForEach-Object { 'GPU=' + $_.Name + ' | driver=' + $_.DriverVersion + ' | mode=' + $_.CurrentHorizontalResolution + 'x' + $_.CurrentVerticalResolution + '@' + $_.CurrentRefreshRate }; Get-CimInstance Win32_Processor | ForEach-Object { 'CPU=' + $_.Name + ' | cores=' + $_.NumberOfCores + ' | threads=' + $_.NumberOfLogicalProcessors }; $o = Get-CimInstance Win32_OperatingSystem; 'OS_VERSION=' + $o.Version + ' build ' + $o.BuildNumber; 'RAM_GB=' + [math]::Round($o.TotalVisibleMemorySize/1MB,1); 'UI_CULTURE=' + [System.Globalization.CultureInfo]::CurrentUICulture.Name; 'OEMCP=' + [System.Text.Encoding]::Default.CodePage" >> "%LOG%" 2>&1
chcp >> "%LOG%" 2>&1
echo PROBE END >> "%LOG%"
