@echo off
REM Builds gallium-render and runs every test. (The real-time and CPU ones need Linux.)
REM See docs\dev\TESTING.md. Needs Python 3 (python.org, or "py" from the installer).
REM
REM Builds into build\testing\, a build of its own with the test tools, so your
REM normal build in build\ isn't changed. The
REM first run takes a while (JUCE downloads again for this folder).
REM
REM With arguments, runs only tests\audio\run.py, which gets them -- e.g.
REM   scripts\test.bat --case nylon-pluck --keep-audio %TEMP%\audio
REM   scripts\test.bat --update            (after changing the sound on purpose)

setlocal
cd /d "%~dp0\.."

cmake -B build\testing -A x64 -DGALLIUM_BUILD_TOOLS=ON >nul
if errorlevel 1 exit /b 1

cmake --build build\testing --config Release --target GalliumRender --parallel
if errorlevel 1 exit /b 1

REM With no arguments, every test there is (tests\CMakeLists.txt).
if "%~1"=="" (
    ctest --test-dir build\testing -C Release --output-on-failure
    exit /b
)

set /p RENDER=<build\testing\gallium-render-Release.txt

set PYTHON=py -3
where py >nul 2>nul || set PYTHON=python

%PYTHON% tests\audio\run.py --renderer "%RENDER%" %*
exit /b
