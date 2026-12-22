@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Starts the Release build and passes every argument through, for example: run.bat --width 1080 --height 1920
set "GAME=%~dp0bin\x64\Release\Breakwater.exe"
if not exist "%GAME%" (
    echo ERROR: "%GAME%" does not exist. Run "build.bat Release" first.
    exit /b 1
)
"%GAME%" %*
set "CODE=%ERRORLEVEL%"
if not "%CODE%"=="0" echo The game ended with exit code %CODE%. Details are in "%~dp0bin\x64\Release\records\breakwater.log".
exit /b %CODE%
