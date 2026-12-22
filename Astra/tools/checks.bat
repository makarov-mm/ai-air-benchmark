@echo off
setlocal
set "VSLANG=1033"
set "TOOLS="
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "TOOLS=%%I\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%TOOLS%" (
    echo Cannot locate the x64 Visual C++ build tools.
    exit /b 2
)
call "%TOOLS%" >nul
if errorlevel 1 (
    echo Cannot initialize the x64 Visual C++ environment.
    exit /b 3
)
if not exist "%~dp0..\obj\tools" mkdir "%~dp0..\obj\tools"
pushd "%~dp0..\obj\tools" || exit /b 4
set "FLAGS=/nologo /std:c++latest /permissive- /utf-8 /O2 /MT /W4 /EHsc"
cl %FLAGS% /MP ..\..\tools\flight.cpp ..\..\world.cpp ..\..\sim.cpp /Fe:flight.exe
if errorlevel 1 goto failed
cl %FLAGS% ..\..\tools\preview.cpp /Fe:preview.exe
if errorlevel 1 goto failed
flight.exe --verify "..\..\checks\patrol.txt"
if errorlevel 1 goto failed
echo PASS - recorded Harbor Patrol keyboard inputs and precision landing.
popd
exit /b 0
:failed
echo The test utilities could not be built or the recorded flight failed.
popd
exit /b 1
