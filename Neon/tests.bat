@echo off
setlocal
set "ROOT_DIR=%~dp0"
if "%ROOT_DIR:~-1%"=="\" set "ROOT_DIR=%ROOT_DIR:~0,-1%"
set "EXE=%ROOT_DIR%\bin\x64\Release\BreakwaterTests.exe"

if not exist "%EXE%" (
    echo [INFO] Test executable not found. Building Release first...
    call "%ROOT_DIR%\build.bat" Release
    if errorlevel 1 exit /b 1
)

"%EXE%" %*
exit /b %ERRORLEVEL%
