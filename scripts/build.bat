@echo off
REM Configures and builds Gallium from a clean checkout. No IDE required --
REM this only needs the Visual Studio *Build Tools* (the C++ compiler and
REM CMake integration), not the Visual Studio IDE itself.
REM
REM First run will take a while: it clones JUCE via CMake FetchContent.
REM Subsequent runs are incremental.
REM
REM Any arguments given are forwarded to the CMake configure step -- e.g.
REM   scripts\build.bat -DGALLIUM_BUILD_AS_INSTRUMENT=ON

cd /d "%~dp0\.."

cmake -B build -A x64 -DCMAKE_BUILD_TYPE=Release %*
if errorlevel 1 exit /b 1

cmake --build build --config Release --parallel
if errorlevel 1 exit /b 1

echo.
echo Build finished.
echo Look under build\Gallium_artefacts\Release\ for VST3 / Standalone binaries.
echo Not auto-copied anywhere by default -- point your DAW at the VST3 folder above as an
echo extra plugin-scan path (see the README's Building section), or pass
echo -DGALLIUM_COPY_PLUGIN_AFTER_BUILD=ON next time to have CMake install it for you.
