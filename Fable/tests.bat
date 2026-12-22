@echo off
rem BREAKWATER - runs the automated tests of the simulation, weapons, mission logic and artificial pilots.
rem The tests use the same simulation code as the game and need neither a window nor a graphics device.
rem Every test prints its own result; the exit code is nonzero when any test fails.
rem A copy of the report is written to bin\x64\Release\tests_report.txt
setlocal EnableExtensions DisableDelayedExpansion
set "BW_EXE=%~dp0bin\x64\Release\breakwater_tests.exe"
if not exist "%BW_EXE%" (
    echo ERROR: "%BW_EXE%" was not found. Run build.bat first.
    exit /b 1
)
"%BW_EXE%" %*
exit /b %ERRORLEVEL%
