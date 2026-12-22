@echo off
setlocal
set "ROOT_DIR=%~dp0"
if "%ROOT_DIR:~-1%"=="\" set "ROOT_DIR=%ROOT_DIR:~0,-1%"
set "EXE=%ROOT_DIR%\bin\x64\Release\Breakwater.exe"

if not exist "%EXE%" (
    echo [ERROR] Release executable not found at "%EXE%".
    echo         Run "build.bat Release" first.
    exit /b 1
)

"%EXE%" %*
exit /b %ERRORLEVEL%
