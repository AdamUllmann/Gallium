#!/usr/bin/env bash
# Configures and builds Gallium from a clean checkout. No IDE required.
#
# First run will take a while: it clones JUCE via CMake FetchContent.
# Subsequent runs are incremental.
#
# Any arguments given are forwarded to the CMake configure step -- e.g.
#   ./scripts/build.sh -DGALLIUM_BUILD_AS_INSTRUMENT=ON
set -euo pipefail

cd "$(dirname "$0")/.."

GENERATOR_ARGS=()
if command -v ninja >/dev/null 2>&1; then
    GENERATOR_ARGS=(-G Ninja)
fi

cmake -B build "${GENERATOR_ARGS[@]}" -DCMAKE_BUILD_TYPE=Release "$@"
cmake --build build --config Release --parallel

echo
echo "Build finished."
echo "Look under build/Gallium_artefacts/Release/ for VST3 / Standalone (/ AU on macOS) binaries."
echo "Not auto-copied anywhere by default -- point your DAW at the VST3 folder above as an"
echo "extra plugin-scan path (see the README's Building section), or pass"
echo "-DGALLIUM_COPY_PLUGIN_AFTER_BUILD=ON next time to have CMake install it for you."
