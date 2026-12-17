#!/usr/bin/env bash
# Builds gallium-render and runs the tests: every demo patch must load, and
# each case in tests/audio/cases.json must still sound like its reference.
# See docs/TESTING.md.
#
# Builds into build-tests/, so your normal build/ folder isn't touched. The
# first run takes a while (JUCE downloads again for this folder).
#
# Any arguments are passed to tests/audio/run.py -- e.g.
#   ./scripts/test.sh --case nylon-pluck --keep-audio /tmp/audio
#   ./scripts/test.sh --update            # after changing the sound on purpose
set -euo pipefail

cd "$(dirname "$0")/.."

GENERATOR_ARGS=()
if command -v ninja >/dev/null 2>&1; then
    GENERATOR_ARGS=(-G Ninja)
fi

cmake -B build-tests "${GENERATOR_ARGS[@]}" -DCMAKE_BUILD_TYPE=Release -DGALLIUM_BUILD_TOOLS=ON >/dev/null
cmake --build build-tests --config Release --target GalliumRender --parallel

RENDER="$(cat build-tests/gallium-render-Release.txt)"
PYTHON="$(command -v python3 || command -v python)"

"$PYTHON" tests/audio/run.py --renderer "$RENDER" --load-check-all
"$PYTHON" tests/audio/run.py --renderer "$RENDER" "$@"
