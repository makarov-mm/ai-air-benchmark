@echo off
rem BREAKWATER - unattended verification sequence. No arguments.
rem
rem   1. clean Release build and Debug build (build.bat)
rem   2. automated tests (tests.bat)
rem   3. window self-test with the Vulkan validation layers: both cameras, pause, resize, minimize, restore,
rem      restart, exit
rem   4. standardized 60-second benchmark at the default size and at 1920 x 1080 (high, medium and low quality)
rem   5. the ten benchmark frames (run.bat --captures)
rem   6. the whole mission flown by the automated test pilot with frames saved at notable moments
rem   7. input recording and replay of the first part of a flight, compared by their state digests
rem   8. a vertical 1080 x 1920 run and a 2560 x 1440 run with frames saved
rem   9. the Debug executable's self-test
rem
rem Every step writes its output to build\logs\verify\ and one line to build\logs\verify\verify_summary.txt.
rem Windows of the game open and close by themselves while this runs (about ten to twenty minutes).
setlocal EnableExtensions DisableDelayedExpansion

for %%I in ("%~dp0.") do set "BW_ROOT=%%~fI"
set "BW_OUT=%BW_ROOT%\build\logs\verify"
set "BW_BIN=%BW_ROOT%\bin\x64\Release"
set "BW_DBG=%BW_ROOT%\bin\x64\Debug"
if not exist "%BW_OUT%\" mkdir "%BW_OUT%"
if not exist "%BW_OUT%\" (
    echo ERROR: The verification folder could not be created: "%BW_OUT%"
    exit /b 2
)
set "BW_SUM=%BW_OUT%\verify_summary.txt"
set /a BW_FAILURES=0
> "%BW_SUM%" echo BREAKWATER verification summary
>> "%BW_SUM%" echo Project folder: "%BW_ROOT%"

rem ---- 1. Builds from a clean state (local records such as the best score are kept) ----------------
if exist "%BW_ROOT%\build\obj\" rmdir /s /q "%BW_ROOT%\build\obj"
if exist "%BW_BIN%\breakwater.exe" del /q "%BW_BIN%\breakwater.exe"
if exist "%BW_BIN%\breakwater_tests.exe" del /q "%BW_BIN%\breakwater_tests.exe"
if exist "%BW_BIN%\shaders\" rmdir /s /q "%BW_BIN%\shaders"
if exist "%BW_DBG%\breakwater.exe" del /q "%BW_DBG%\breakwater.exe"
if exist "%BW_DBG%\breakwater_tests.exe" del /q "%BW_DBG%\breakwater_tests.exe"
if exist "%BW_DBG%\shaders\" rmdir /s /q "%BW_DBG%\shaders"

echo [1/9] Release build ...
call "%BW_ROOT%\build.bat" Release > "%BW_OUT%\01_build_release.txt" 2>&1
call :record "clean Release build" %ERRORLEVEL%
if not exist "%BW_BIN%\breakwater.exe" goto :finish

echo [1/9] Debug build ...
call "%BW_ROOT%\build.bat" Debug > "%BW_OUT%\02_build_debug.txt" 2>&1
call :record "Debug build" %ERRORLEVEL%

rem ---- 2. Automated tests --------------------------------------------------------------------------
echo [2/9] Automated tests ...
call "%BW_ROOT%\tests.bat" > "%BW_OUT%\03_tests.txt" 2>&1
call :record "automated tests" %ERRORLEVEL%

rem ---- 3. Window self-test -------------------------------------------------------------------------
echo [3/9] Window self-test ...
call "%BW_ROOT%\run.bat" --selftest --validation > "%BW_OUT%\04_selftest.txt" 2>&1
call :record "window self-test with validation layers" %ERRORLEVEL%
call :keep selftest_log.txt 04_selftest_report.txt

rem ---- 4. Benchmark --------------------------------------------------------------------------------
echo [4/9] Benchmark at the default size ...
call "%BW_ROOT%\run.bat" --benchmark > "%BW_OUT%\05_benchmark_default.txt" 2>&1
call :record "benchmark at the default size" %ERRORLEVEL%
call :keep benchmark_summary.txt 05_benchmark_default_summary.txt
call :keep benchmark_frames.csv 05_benchmark_default_frames.csv

echo [4/9] Benchmark at 1920 x 1080 ...
call "%BW_ROOT%\run.bat" --benchmark --width 1920 --height 1080 > "%BW_OUT%\06_benchmark_1080p.txt" 2>&1
call :record "benchmark at 1920 x 1080" %ERRORLEVEL%
call :keep benchmark_summary.txt 06_benchmark_1080p_summary.txt
call :keep benchmark_frames.csv 06_benchmark_1080p_frames.csv

echo [4/9] Benchmark at 1920 x 1080 with medium and low quality ...
call "%BW_ROOT%\run.bat" --benchmark --width 1920 --height 1080 --quality medium > "%BW_OUT%\06b_benchmark_1080p_medium.txt" 2>&1
call :record "benchmark at 1920 x 1080, medium quality" %ERRORLEVEL%
call :keep benchmark_summary.txt 06b_benchmark_1080p_medium_summary.txt
call "%BW_ROOT%\run.bat" --benchmark --width 1920 --height 1080 --quality low > "%BW_OUT%\06c_benchmark_1080p_low.txt" 2>&1
call :record "benchmark at 1920 x 1080, low quality" %ERRORLEVEL%
call :keep benchmark_summary.txt 06c_benchmark_1080p_low_summary.txt

rem ---- 5. Benchmark frames -------------------------------------------------------------------------
echo [5/9] Benchmark frames ...
call "%BW_ROOT%\run.bat" --captures --validation > "%BW_OUT%\07_captures.txt" 2>&1
call :record "benchmark frame capture with validation layers" %ERRORLEVEL%

rem ---- 6. Whole mission by the automated test pilot ----------------------------------------------
echo [6/9] Mission flown by the automated test pilot ...
call "%BW_ROOT%\run.bat" --test-pilot --invulnerable --fixed-step --no-vsync --capture-events > "%BW_OUT%\08_mission_test_pilot.txt" 2>&1
call :record "mission by the test pilot with the invulnerability fixture" %ERRORLEVEL%

echo [6/9] Mission flown by the automated test pilot without the fixture ...
call "%BW_ROOT%\run.bat" --test-pilot --fixed-step --no-vsync --exit-after 1500 > "%BW_OUT%\09_mission_fair.txt" 2>&1
call :record "mission by the test pilot in a fair fight" %ERRORLEVEL%

rem ---- 7. Input recording and replay ---------------------------------------------------------------
echo [7/9] Input recording and replay ...
call "%BW_ROOT%\run.bat" --test-pilot --fixed-step --no-vsync --exit-after 75 --record-input "%BW_OUT%\recorded_input.txt" > "%BW_OUT%\10_record.txt" 2>&1
call :record "input recording" %ERRORLEVEL%
call "%BW_ROOT%\run.bat" --replay-input "%BW_OUT%\recorded_input.txt" --fixed-step --no-vsync --exit-after 75 > "%BW_OUT%\11_replay.txt" 2>&1
call :record "input replay" %ERRORLEVEL%
call "%BW_ROOT%\run.bat" --replay-input "%BW_OUT%\recorded_input.txt" --no-vsync --exit-after 75 > "%BW_OUT%\12_replay_real_time.txt" 2>&1
call :record "input replay in real time" %ERRORLEVEL%
rem The three runs must end on the same physics tick in the same state: compare their final log lines.
set "BW_REC="
set "BW_REP="
set "BW_REPRT="
for /f "usebackq tokens=*" %%L in (`findstr /c:"state digest" "%BW_OUT%\10_record.txt"`) do set "BW_REC=%%L"
for /f "usebackq tokens=*" %%L in (`findstr /c:"state digest" "%BW_OUT%\11_replay.txt"`) do set "BW_REP=%%L"
for /f "usebackq tokens=*" %%L in (`findstr /c:"state digest" "%BW_OUT%\12_replay_real_time.txt"`) do set "BW_REPRT=%%L"
set /a BW_DIFFERENT=1
if defined BW_REC if "%BW_REC%"=="%BW_REP%" if "%BW_REC%"=="%BW_REPRT%" set /a BW_DIFFERENT=0
call :record "both replays end in the recorded state with the same tick count and state digest" %BW_DIFFERENT%

rem ---- 8. Other window shapes ----------------------------------------------------------------------
echo [8/9] Vertical window ...
call "%BW_ROOT%\run.bat" --width 1080 --height 1920 --test-pilot --fixed-step --no-vsync --capture-at 3,24,62 --exit-after 64 > "%BW_OUT%\13_vertical.txt" 2>&1
call :record "vertical 1080 x 1920 run" %ERRORLEVEL%
call :keep captures\gameplay_0003s.bmp vertical_0003s.bmp
call :keep captures\gameplay_0024s.bmp vertical_0024s.bmp
call :keep captures\gameplay_0062s.bmp vertical_0062s.bmp
call "%BW_ROOT%\run.bat" --width 1080 --height 1920 --clean --test-pilot --fixed-step --no-vsync --capture-at 24 --exit-after 26 > "%BW_OUT%\14_vertical_clean.txt" 2>&1
call :record "vertical clean-mode run" %ERRORLEVEL%
call :keep captures\gameplay_0024s.bmp vertical_clean_0024s.bmp
echo [8/9] 2560 x 1440 window ...
call "%BW_ROOT%\run.bat" --width 2560 --height 1440 --test-pilot --fixed-step --no-vsync --capture-at 24 --exit-after 26 > "%BW_OUT%\15_1440p.txt" 2>&1
call :record "2560 x 1440 run" %ERRORLEVEL%
call :keep captures\gameplay_0024s.bmp wide_1440p_0024s.bmp

rem ---- 9. Debug executable -------------------------------------------------------------------------
echo [9/9] Debug executable ...
if not exist "%BW_DBG%\breakwater.exe" goto :no_debug_executable
"%BW_DBG%\breakwater.exe" --selftest > "%BW_OUT%\16_debug_selftest.txt" 2>&1
call :record "Debug executable self-test" %ERRORLEVEL%
goto :finish
:no_debug_executable
call :record "Debug executable self-test" 9009

:finish
>> "%BW_SUM%" echo Steps that failed: %BW_FAILURES%
if "%BW_FAILURES%"=="0" (
    >> "%BW_SUM%" echo Result: ALL STEPS FINISHED WITH EXIT CODE 0
    echo Verification finished: every step returned exit code 0.
) else (
    >> "%BW_SUM%" echo Result: SOME STEPS FAILED
    echo Verification finished: %BW_FAILURES% step^(s^) failed. See "%BW_SUM%".
)
echo Summary: "%BW_SUM%"
exit /b %BW_FAILURES%

:record
rem %1 step name (quoted), %2 exit code
if "%~2"=="0" (
    >> "%BW_SUM%" echo PASS  %~1
    echo        PASS  %~1
) else (
    >> "%BW_SUM%" echo FAIL  %~1 - exit code %~2
    echo        FAIL  %~1 - exit code %~2
    set /a BW_FAILURES+=1
)
if exist "%BW_BIN%\breakwater.log" copy /y "%BW_BIN%\breakwater.log" "%BW_OUT%\last_game_log.txt" > nul
exit /b 0

:keep
rem %1 file below the Release folder, %2 name in the verification folder
if exist "%BW_BIN%\%~1" copy /y "%BW_BIN%\%~1" "%BW_OUT%\%~2" > nul
exit /b 0
