@echo off
setlocal
if not exist "%~dp0bin\x64\Release\Breakwater.exe" (
 call "%~dp0build.bat" Release
 if errorlevel 1 exit /b 1
)
"%~dp0bin\x64\Release\Breakwater.exe" --tests
exit /b %errorlevel%
