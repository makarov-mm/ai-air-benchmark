@echo off
rem BREAKWATER - runs the standardized 60-second benchmark four times: at the default window size and at
rem 1920 x 1080 with high, medium and low quality. Summaries and per-frame files are kept in
rem build\logs\benchmark. Close other programs that use the graphics card first; they distort the result.
setlocal EnableExtensions DisableDelayedExpansion

for %%I in ("%~dp0..") do set "BW_ROOT=%%~fI"
set "BW_BIN=%BW_ROOT%\bin\x64\Release"
set "BW_OUT=%BW_ROOT%\build\logs\benchmark"
if not exist "%BW_BIN%\breakwater.exe" (
    echo ERROR: "%BW_BIN%\breakwater.exe" was not found. Run build.bat Release first.
    exit /b 2
)
if not exist "%BW_OUT%\" mkdir "%BW_OUT%"
if not exist "%BW_OUT%\" (
    echo ERROR: The folder for the results could not be created: "%BW_OUT%"
    exit /b 2
)
set /a BW_FAILURES=0

call :one default_high
call :one 1080p_high --width 1920 --height 1080
call :one 1080p_medium --width 1920 --height 1080 --quality medium
call :one 1080p_low --width 1920 --height 1080 --quality low

echo Results: "%BW_OUT%"
exit /b %BW_FAILURES%

:one
rem %1 name of the run, the remaining arguments go to the game
set "BW_NAME=%~1"
echo Benchmark %BW_NAME% ...
"%BW_BIN%\breakwater.exe" --benchmark %2 %3 %4 %5 %6 %7 > "%BW_OUT%\%BW_NAME%_log.txt" 2>&1
if errorlevel 1 (
    echo        FAILED or not valid, see "%BW_OUT%\%BW_NAME%_log.txt"
    set /a BW_FAILURES+=1
)
if exist "%BW_BIN%\benchmark_summary.txt" copy /y "%BW_BIN%\benchmark_summary.txt" "%BW_OUT%\%BW_NAME%_summary.txt" > nul
if exist "%BW_BIN%\benchmark_frames.csv" copy /y "%BW_BIN%\benchmark_frames.csv" "%BW_OUT%\%BW_NAME%_frames.csv" > nul
exit /b 0
