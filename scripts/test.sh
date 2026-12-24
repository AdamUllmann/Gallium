#!/usr/bin/env bash
# Builds gallium-render and runs the tests: every demo patch must load, each
# case in tests/audio/cases.json must still sound like its reference, sound the
# same at any block size, survive saving and reopening unchanged, report a
# long enough tail, and (on Linux) never allocate or lock on the audio thread.
# See docs/dev/TESTING.md.
#
# Builds into build/testing/, a build of its own with the test tools, so your
# normal build in build/ isn't changed. The
# first run takes a while (JUCE downloads again for this folder).
#
# Any arguments are passed to tests/audio/run.py -- e.g.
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

"$PYTHON" tests/audio/run.py --renderer "$RENDER" --load-check-all
"$PYTHON" tests/audio/run.py --renderer "$RENDER" "$@"

# With no arguments, also the checks that need no references.
# (--cpu, the instruction-count check, takes a minute or two and needs
# valgrind: run it on its own with ./scripts/test.sh --cpu.)
if [ $# -eq 0 ]; then
    "$PYTHON" tests/audio/run.py --renderer "$RENDER" --block-sweep
    "$PYTHON" tests/audio/run.py --renderer "$RENDER" --roundtrip
    "$PYTHON" tests/audio/run.py --renderer "$RENDER" --tail
    "$RENDER" "demos/Instruments/Gallium Bloom.json" --newer-state-check
    "$RENDER" "demos/Instruments/Nylon Pluck.json" --effects-check --seed 1
    "$RENDER" "demos/Instruments/Drum Kit.json" --switch-check
    "$RENDER" --arp-check
    "$RENDER" --macros-check
    "$RENDER" --filter-check
    "$RENDER" --text-check
    "$PYTHON" tests/audio/run.py --renderer "$RENDER" --rt     # skips itself off Linux
fi
