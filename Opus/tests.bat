@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Runs the automated tests without a window or a graphics device. Returns a nonzero exit code on failure.
set "TESTS=%~dp0bin\x64\Release\BreakwaterTests.exe"
if not exist "%TESTS%" (
    echo The test program is missing, building it first.
    call "%~dp0build.bat" Release || exit /b 1
)
"%TESTS%" %*
exit /b %ERRORLEVEL%
