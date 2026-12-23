#!/usr/bin/env bash
# Packs built plugins into one release download for this system, with its
# install steps (docs/manual/install/<system>.txt), Gallium's LICENSE, the
# licences of the fonts and of the third-party code in the build, and the
# credits for the built-in samples.
# Used by .github/workflows/release.yml; see docs/dev/RELEASING.md.
#
#   scripts/package-release.sh VERSION INSTRUMENT_BUILD FX_BUILD OUT_DIR
#
# INSTRUMENT_BUILD and FX_BUILD are build folders configured with
# GALLIUM_BUILD_AS_INSTRUMENT=ON and OFF. Writes
# OUT_DIR/Gallium-VERSION-<system>.zip (.tar.gz on Linux, to keep the
# standalone executable).
set -euo pipefail

if [ $# -ne 4 ]; then
    sed -n '2,13p' "$0"
    exit 2
fi

version=$1
inst=$2/Gallium_artefacts/Release
fx=$3/Gallium_artefacts/Release
mkdir -p "$4"
out=$(cd "$4" && pwd)
root=$(cd "$(dirname "$0")/.." && pwd)

case "$(uname -s)" in
    Darwin)               os=macOS ;;
    Linux)                os=Linux ;;
    MINGW*|MSYS*|CYGWIN*) os=Windows ;;
    *) echo "package-release.sh: unknown system $(uname -s)" >&2; exit 1 ;;
esac

name=Gallium-$version-$os
stage=$out/.stage/$name
rm -rf "$out/.stage"
mkdir -p "$stage/Licenses"

cp -R "$inst/VST3/Gallium.vst3" "$fx/VST3/Gallium FX.vst3" "$stage/"
case $os in
    macOS)   cp -R "$inst/AU/Gallium.component" "$fx/AU/Gallium FX.component" \
                   "$inst/Standalone/Gallium.app" "$stage/" ;;
    Windows) cp "$inst/Standalone/Gallium.exe" "$stage/" ;;
    Linux)   cp "$inst/Standalone/Gallium" "$stage/" ;;
esac
# The install steps link to the manual as it was for this version, so the
# link keeps working, and keeps matching, whatever changes later.
sed "s#/blob/main/#/blob/v$version/#g" "$root/docs/manual/install/$os.txt" > "$stage/INSTALL.txt"
cp "$root/LICENSE" "$stage/LICENSE.txt"
cp "$root"/Resources/Fonts/*-LICENSE.txt "$stage/Licenses/"
# Who recorded the built-in samples, and their licences: the piano's (CC BY)
# asks for its credit to go with every copy.
cp "$root/Resources/Samples/CREDITS.md" "$stage/Licenses/Samples-CREDITS.txt"

# The licences of the code JUCE builds into Gallium, taken from the JUCE it
# was built with (its list: LICENSE.md in JUCE). Each requires its notice to
# go with the builds.
juce=$(sed -n 's/^JUCE_SOURCE_DIR:STATIC=//p' "$2/CMakeCache.txt")
if [ -z "$juce" ] || [ ! -d "$juce/modules" ]; then
    echo "package-release.sh: can't find the JUCE source in $2/CMakeCache.txt" >&2
    exit 1
fi
m=$juce/modules
notices=$stage/Licenses/THIRD-PARTY-NOTICES.txt
notice() {   # title, licence file
    if [ ! -f "$2" ]; then
        echo "package-release.sh: missing licence file $2 (has JUCE moved it? see its LICENSE.md)" >&2
        exit 1
    fi
    printf '\n==============================================================================\n%s\n==============================================================================\n\n' "$1" >> "$notices"
    cat "$2" >> "$notices"
}
{
    echo "Third-party software in Gallium"
    echo
    echo "Gallium is built with JUCE (https://juce.com), used under the JUCE 8"
    echo "licence. JUCE includes the software below, under these licences."
    echo
    echo "This software is based in part on the work of the Independent JPEG Group."
} > "$notices"
notice "VST3 SDK (Steinberg Media Technologies GmbH)" "$m/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt"
notice "FLAC" "$m/juce_audio_formats/codecs/flac/Flac Licence.txt"
notice "Ogg Vorbis" "$m/juce_audio_formats/codecs/oggvorbis/Ogg Vorbis Licence.txt"
notice "libpng" "$m/juce_graphics/image_formats/pnglib/LICENSE"
notice "HarfBuzz" "$m/juce_graphics/fonts/harfbuzz/COPYING"
notice "SheenBidi" "$m/juce_graphics/unicode/sheenbidi/LICENSE"
if [ "$os" = macOS ]; then
    notice "AudioUnitSDK (Apple Inc.)" "$m/juce_audio_plugin_client/AU/AudioUnitSDK/LICENSE.txt"
fi

case $os in
    macOS)
        # Not signed with a developer ID (docs/dev/RELEASING.md): an ad-hoc
        # signature keeps each bundle's signature consistent after copying.
        for bundle in "$stage"/*.vst3 "$stage"/*.component "$stage"/*.app; do
            codesign --force --deep --sign - "$bundle"
        done
        echo "Architectures: $(lipo -archs "$stage/Gallium.vst3/Contents/MacOS/Gallium")"
        ditto -c -k --keepParent "$stage" "$out/$name.zip" ;;
    Windows)
        # Git Bash has no zip; CMake can make one.
        (cd "$out/.stage" && cmake -E tar cf "$out/$name.zip" --format=zip "$name") ;;
    Linux)
        tar -C "$out/.stage" -czf "$out/$name.tar.gz" "$name" ;;
esac

rm -rf "$out/.stage"
ls -l "$out"
