@echo off
rem BREAKWATER - starts the Release build of the game. Every argument is passed on unchanged.
rem Examples:
rem   run.bat                               play Harbor Patrol
rem   run.bat --width 1080 --height 1920    play in a vertical window
rem   run.bat --benchmark                   standardized 60-second graphics benchmark
rem   run.bat --captures                    save the ten benchmark frames to bin\x64\Release\captures
rem   run.bat --record-input flight.txt     record the controls; --replay-input flight.txt replays them
rem   run.bat --help                        list every option
setlocal EnableExtensions DisableDelayedExpansion
set "BW_EXE=%~dp0bin\x64\Release\breakwater.exe"
if not exist "%BW_EXE%" (
    echo ERROR: "%BW_EXE%" was not found. Run build.bat first.
    exit /b 1
)
"%BW_EXE%" %*
exit /b %ERRORLEVEL%
