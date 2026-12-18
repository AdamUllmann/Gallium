@echo off
REM Builds gallium-render and runs the tests: every demo patch must load, each
REM case in tests\audio\cases.json must still sound like its reference, sound
REM the same at any block size, survive saving and reopening unchanged, and
REM report a long enough tail. (The real-time and CPU checks need Linux.)
REM See docs\dev\TESTING.md. Needs Python 3 (python.org, or "py" from the installer).
REM
REM Builds into build-tests\, so your normal build\ folder isn't touched. The
REM first run takes a while (JUCE downloads again for this folder).
REM
REM Any arguments are passed to tests\audio\run.py -- e.g.
REM   scripts\test.bat --case nylon-pluck --keep-audio %TEMP%\audio
REM   scripts\test.bat --update            (after changing the sound on purpose)

setlocal
cd /d "%~dp0\.."

cmake -B build-tests -A x64 -DGALLIUM_BUILD_TOOLS=ON >nul
if errorlevel 1 exit /b 1

cmake --build build-tests --config Release --target GalliumRender --parallel
if errorlevel 1 exit /b 1

set /p RENDER=<build-tests\gallium-render-Release.txt

set PYTHON=py -3
where py >nul 2>nul || set PYTHON=python

%PYTHON% tests\audio\run.py --renderer "%RENDER%" --load-check-all
if errorlevel 1 exit /b 1
%PYTHON% tests\audio\run.py --renderer "%RENDER%" %*
if errorlevel 1 exit /b 1

REM With no arguments, also the checks that need no references.
if "%~1"=="" (
    %PYTHON% tests\audio\run.py --renderer "%RENDER%" --block-sweep
    if errorlevel 1 exit /b 1
    %PYTHON% tests\audio\run.py --renderer "%RENDER%" --roundtrip
    if errorlevel 1 exit /b 1
    %PYTHON% tests\audio\run.py --renderer "%RENDER%" --tail
    if errorlevel 1 exit /b 1
)
exit /b 0
