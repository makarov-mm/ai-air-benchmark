@echo off
setlocal EnableExtensions

set "ROOT_DIR=%~dp0"
set "EXE_PATH=%ROOT_DIR%bin\x64\Release\Breakwater.exe"

if not exist "%EXE_PATH%" (
    echo [RUN ERROR] Release executable not found at "%EXE_PATH%". Run "build.bat Release" first.
    exit /b 1
)

"%EXE_PATH%" %*
set "EXIT_CODE=%ERRORLEVEL%"
if not "%EXIT_CODE%"=="0" (
    echo [RUN ERROR] Breakwater exited with error code %EXIT_CODE%.
)
exit /b %EXIT_CODE%
