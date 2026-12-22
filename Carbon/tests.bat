@echo off
setlocal EnableExtensions

set "ROOT_DIR=%~dp0"
set "TEST_EXE=%ROOT_DIR%build\tests\x64\Release\BreakwaterTests.exe"

if not exist "%TEST_EXE%" (
    echo [TESTS] Release test binary not found. Building Release configuration...
    call "%ROOT_DIR%build.bat" Release
    if errorlevel 1 (
        echo [TESTS ERROR] Failed to build BreakwaterTests.
        exit /b 1
    )
)

echo [TESTS] Running automated headless test suite...
"%TEST_EXE%" %*
set "EXIT_CODE=%ERRORLEVEL%"
if not "%EXIT_CODE%"=="0" (
    echo [TESTS FAILED] Test suite exited with nonzero code %EXIT_CODE%.
    exit /b %EXIT_CODE%
)

echo [TESTS PASSED] All automated checks succeeded.
exit /b 0
