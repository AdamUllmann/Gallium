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
PARALLEL_ARGS=(--parallel)
if command -v ninja >/dev/null 2>&1; then
    GENERATOR_ARGS=(-G Ninja)
else
    # Without a number, make starts every compile at once and can run out of memory.
    PARALLEL_ARGS=(--parallel "$(getconf _NPROCESSORS_ONLN 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)")
fi

cmake -B build "${GENERATOR_ARGS[@]}" -DCMAKE_BUILD_TYPE=Release "$@"
cmake --build build --config Release "${PARALLEL_ARGS[@]}"

echo
echo "Build finished."
echo "Look under build/Gallium_artefacts/Release/ for VST3 / Standalone (/ AU on macOS) binaries."
echo "Not auto-copied anywhere by default -- point your DAW at the VST3 folder above as an"
echo "extra plugin-scan path (see Installation in README.md), or pass"
echo "-DGALLIUM_COPY_PLUGIN_AFTER_BUILD=ON next time to have CMake install it for you."
