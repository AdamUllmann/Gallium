#!/usr/bin/env bash
# Builds gallium-render and runs every test. See docs/dev/TESTING.md.
#
# Builds into build/testing/, a build of its own with the test tools, so your
# normal build in build/ isn't changed. The
# first run takes a while (JUCE downloads again for this folder).
#
# With arguments, runs only tests/audio/run.py, which gets them -- e.g.
#   ./scripts/test.sh --case nylon-pluck --keep-audio /tmp/audio
#   ./scripts/test.sh --update            # after changing the sound on purpose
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

cmake -B build/testing "${GENERATOR_ARGS[@]}" -DCMAKE_BUILD_TYPE=Release -DGALLIUM_BUILD_TOOLS=ON >/dev/null
cmake --build build/testing --config Release --target GalliumRender "${PARALLEL_ARGS[@]}"

RENDER="$(cat build/testing/gallium-render-Release.txt)"
PYTHON="$(command -v python3 || command -v python)"

# With no arguments, every test there is (tests/CMakeLists.txt) but the CPU
# one, which needs the machine it was measured on: ./scripts/test.sh --cpu
if [ $# -eq 0 ]; then
    exec ctest --test-dir build/testing -C Release --output-on-failure -E '^cpu$'
fi

"$PYTHON" tests/audio/run.py --renderer "$RENDER" "$@"
