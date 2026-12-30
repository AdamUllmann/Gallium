cmake_minimum_required(VERSION 3.22)

# macOS: the oldest version the built plugin runs on (has to be set before
# project()). Raise it if Gallium ever needs something newer; CI builds with
# it, so using something newer than this fails there first.
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Oldest macOS version Gallium runs on")

# The version hosts are shown; a release is tagged v<this> (docs/dev/RELEASING.md).
project(Gallium VERSION 0.1.5 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Windows: build the C++ runtime into the plugin, so it runs without
# Microsoft's Visual C++ Redistributable being installed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# -----------------------------------------------------------------------------
# JUCE is fetched automatically at configure time -- nobody has to install an
# SDK, clone JUCE manually, or open a project in an IDE to build Gallium.
#
# Written against JUCE 8.0.x's CMake + AudioPlayHead APIs. JUCE 9 is out as of
# this writing; bump GALLIUM_JUCE_TAG if you want it, but skim JUCE's
# BREAKING_CHANGES.md first, since AudioPlayHead / plugin-client internals do
# change between majors.
# -----------------------------------------------------------------------------
include(FetchContent)

set(GALLIUM_JUCE_TAG "8.0.15" CACHE STRING "JUCE git tag to build Gallium against")

FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        ${GALLIUM_JUCE_TAG}
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(JUCE)

# -----------------------------------------------------------------------------
# Plugin formats.
#   VST3       -- SDK is bundled inside JUCE, nothing extra required.
#   Standalone -- lets you run/debug Gallium as a normal desktop app, with no
#                 DAW involved at all. Genuinely useful during development.
#   AU         -- macOS only, uses the system AudioUnit SDK (also no download).
# VST2 is deliberately not offered: its SDK is no longer distributable and
# Steinberg has discontinued it.
# -----------------------------------------------------------------------------
set(GALLIUM_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND GALLIUM_FORMATS AU)
endif()

# -----------------------------------------------------------------------------
# Instrument vs Effect: this decides where your DAW will even let you put
# Gallium, which in turn decides how MIDI and real-time audio input actually
# reach it. See "Getting audio in" in docs/manual/USAGE.md for host-specific
# instructions, and in docs/dev/NOTES_BY_CLAUDE.md for the full reasoning;
# short version:
#
#   ON (default) -- builds Gallium as an Instrument (VST3 "Instrument"/AU
#   kAudioUnitType_MusicDevice). This is the slot every host guarantees MIDI
#   delivery to, which is why it's the default: MIDI is the harder of the
#   two to get any other way. Audio input isn't out of reach here either --
#   Ableton Live, Bitwig, Reaper, Cubase, and FL Studio all support routing
#   audio into a secondary/sidechain input bus on an instrument device,
#   which is exactly the bus Gallium already declares. It just needs to be
#   set up in your DAW's own routing UI, which varies by host -- see
#   docs/manual/USAGE.md for where to look in each.
#
#   OFF -- builds Gallium as a plain audio Effect (VST3 "Fx"/AU
#   kAudioUnitType_MusicEffect). Insert it directly on any audio track and
#   it automatically receives that track's live signal with zero setup --
#   the more reliable choice if audio input matters more to you than MIDI
#   for a given patch. MIDI-to-effect routing does exist in several hosts
#   (Ableton Live 11+'s "MIDI From" on audio tracks, AU's MusicEffect type
#   on Logic, Reaper's generally flexible routing), just less universally
#   than MIDI-to-instrument.
#
# The two variants get different PRODUCT_NAME/PLUGIN_CODE so they can be
# installed side by side without one silently overwriting the other --
# nothing stops you building and keeping both, and picking whichever suits
# a given patch.
# -----------------------------------------------------------------------------
option(GALLIUM_BUILD_AS_INSTRUMENT
    "Build Gallium as a VST3/AU Instrument instead of an Effect. See the comment above this option in CMakeLists.txt."
    ON)

# The plugin codes and bundle IDs are what hosts know each plugin by: a saved
# project finds Gallium again through them. Never change them -- see
# docs/dev/COMPATIBILITY.md.
if(GALLIUM_BUILD_AS_INSTRUMENT)
    set(GALLIUM_PRODUCT_NAME     "Gallium")
    set(GALLIUM_PLUGIN_CODE      "Gal1")
    set(GALLIUM_BUNDLE_ID        "com.adamullmann.gallium")
    set(GALLIUM_IS_SYNTH         TRUE)
    set(GALLIUM_VST3_CATEGORIES  Instrument Synth)
    set(GALLIUM_AU_MAIN_TYPE     kAudioUnitType_MusicDevice)
else()
    set(GALLIUM_PRODUCT_NAME     "Gallium FX")
    set(GALLIUM_PLUGIN_CODE      "Galf")   # one capital letter only, as Audio Units require
    set(GALLIUM_BUNDLE_ID        "com.adamullmann.gallium-fx")
    set(GALLIUM_IS_SYNTH         FALSE)
    set(GALLIUM_VST3_CATEGORIES  Fx)
    # kAudioUnitType_MusicEffect, not the plain kAudioUnitType_Effect --
    # specifically the AU type for "an effect that also wants MIDI", which
    # is exactly Gallium's shape here (audio in on the main bus, MIDI for
    # generator nodes like Oscillator).
    set(GALLIUM_AU_MAIN_TYPE     kAudioUnitType_MusicEffect)
endif()

# -----------------------------------------------------------------------------
# Whether the build tries to auto-copy the finished plugin into the system
# VST3/AU folder. Defaults OFF: on Windows, that folder
# (C:\Program Files\Common Files\VST3) needs admin rights to write to, and a
# plain terminal build will otherwise fail at the very last step -- after
# everything has already compiled successfully -- with a permission-denied
# error from the copy itself. Point your DAW at
# build/Gallium_artefacts/Release/VST3/ as an extra plugin-scan folder
# instead (most hosts support this in their plugin-path preferences): it
# needs setting up once, never needs an elevated terminal, and picks up
# every future rebuild automatically with no copy step at all. Turn this
# back on with -DGALLIUM_COPY_PLUGIN_AFTER_BUILD=ON if you'd rather have it
# installed to the standard location (e.g. you're already building from an
# elevated terminal, or you're on macOS/Linux where this is less commonly a
# problem).
# -----------------------------------------------------------------------------
option(GALLIUM_COPY_PLUGIN_AFTER_BUILD
    "Auto-copy the built plugin into the system VST3/AU folder. See the comment above this option in CMakeLists.txt."
    OFF)

# Linux: seeing whether there's a new version (Source/Editor/UpdateChecker.h)
# takes libcurl. Gallium looks for it when it needs it, and runs without it, so
# all that's needed here is its header (libcurl4-openssl-dev). Without that, the
# build leaves this out.
set(GALLIUM_USE_CURL FALSE)
if(NOT APPLE AND NOT WIN32)
    find_path(GALLIUM_CURL_INCLUDE_DIR curl/curl.h)
    if(GALLIUM_CURL_INCLUDE_DIR)
        set(GALLIUM_USE_CURL TRUE)
    else()
        message(STATUS "No curl/curl.h (libcurl4-openssl-dev): this Gallium won't be able to say when there's a new version")
    endif()
endif()

juce_add_plugin(Gallium
    COMPANY_NAME                "Ullmann Audio"
    COMPANY_COPYRIGHT           "Copyright 2026 Adam Ullmann"
    COMPANY_WEBSITE             "https://github.com/AdamUllmann/Gallium"
    BUNDLE_ID                   "${GALLIUM_BUNDLE_ID}"
    PLUGIN_MANUFACTURER_CODE    Galm
    PLUGIN_CODE                 ${GALLIUM_PLUGIN_CODE}
    FORMATS                     ${GALLIUM_FORMATS}
    PRODUCT_NAME                "${GALLIUM_PRODUCT_NAME}"
    IS_SYNTH                    ${GALLIUM_IS_SYNTH}
    NEEDS_MIDI_INPUT             TRUE
    NEEDS_MIDI_OUTPUT            FALSE
    IS_MIDI_EFFECT               FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS  FALSE
    NEEDS_CURL                   ${GALLIUM_USE_CURL}
    VST3_CATEGORIES              ${GALLIUM_VST3_CATEGORIES}
    AU_MAIN_TYPE                 ${GALLIUM_AU_MAIN_TYPE}
    COPY_PLUGIN_AFTER_BUILD      ${GALLIUM_COPY_PLUGIN_AFTER_BUILD}
    # The app and plugin icon (Resources/Logo). The small one is drawn for
    # 16 and 32 px; the build makes every other size from the big one.
    ICON_BIG                     "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Logo/gallium-icon-1024.png"
    ICON_SMALL                   "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Logo/gallium-icon-32.png"
)

juce_generate_juce_header(Gallium)

# -----------------------------------------------------------------------------
# Files compiled into the plugin (Source/Editor/SkinManager, GalliumLookAndFeel):
#   - the built-in skins, Resources/Skins/*.json;
#   - the typefaces skins can use: Inter (the default), Rajdhani, Space Mono,
#     Silkscreen, Barlow Condensed and Varela Round, all under the SIL Open
#     Font License (Resources/Fonts/*-LICENSE.txt).
# Adding a .json file to Resources/Skins adds a built-in skin.
# -----------------------------------------------------------------------------
file(GLOB GALLIUM_BUILTIN_SKINS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Skins/*.json")
juce_add_binary_data(GalliumBinaryData
    HEADER_NAME GalliumBinaryData.h
    NAMESPACE   GalliumBinaryData
    SOURCES
        Resources/Fonts/Inter-Regular.ttf
        Resources/Fonts/Inter-SemiBold.ttf
        Resources/Fonts/Inter-Italic.ttf
        Resources/Fonts/Rajdhani-Regular.ttf
        Resources/Fonts/Rajdhani-SemiBold.ttf
        Resources/Fonts/SpaceMono-Regular.ttf
        Resources/Fonts/SpaceMono-Bold.ttf
        Resources/Fonts/SpaceMono-Italic.ttf
        Resources/Fonts/Silkscreen-Regular.ttf
        Resources/Fonts/Silkscreen-Bold.ttf
        Resources/Fonts/BarlowCondensed-Regular.ttf
        Resources/Fonts/BarlowCondensed-SemiBold.ttf
        Resources/Fonts/BarlowCondensed-Italic.ttf
        Resources/Fonts/VarelaRound-Regular.ttf
        ${GALLIUM_BUILTIN_SKINS}
)
set_target_properties(GalliumBinaryData PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

# The demo patches, built in for the patch browser (Graph/PatchLibrary.h):
# every .json in demos/Instruments, demos/Effects and demos/Tutorials, plus demos/index.json,
# which lists them. Kept apart from GalliumBinaryData, whose .json files
# are all taken to be skins.
file(GLOB GALLIUM_DEMOS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/demos/Instruments/*.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/demos/Effects/*.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/demos/Tutorials/*.json")
juce_add_binary_data(GalliumDemos
    HEADER_NAME GalliumDemos.h
    NAMESPACE   GalliumDemos
    SOURCES
        demos/index.json
        ${GALLIUM_DEMOS}
)
set_target_properties(GalliumDemos PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

# The built-in effects (Graph/EffectLibrary.h): every .json in
# Resources/Effects, with index.json giving their order, category and
# one-line description. Its own target for the same reason as the demos.
file(GLOB GALLIUM_EFFECTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Effects/*.json")
list(REMOVE_ITEM GALLIUM_EFFECTS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Effects/index.json")
juce_add_binary_data(GalliumEffects
    HEADER_NAME GalliumEffects.h
    NAMESPACE   GalliumEffects
    SOURCES
        Resources/Effects/index.json
        ${GALLIUM_EFFECTS}
)
set_target_properties(GalliumEffects PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

# The built-in samples (Graph/SampleLibrary.h): every .ogg in Resources/Samples,
# loaded by name from a Sampler ("sample" in a patch) and used by the sampled
# demo patches. Where each recording comes from is in
# Resources/Samples/SOURCES.md.
file(GLOB GALLIUM_SAMPLES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Samples/*.ogg")
juce_add_binary_data(GalliumSamples
    HEADER_NAME GalliumSamples.h
    NAMESPACE   GalliumSamples
    SOURCES
        ${GALLIUM_SAMPLES}
)
set_target_properties(GalliumSamples PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

# The built-in wavetables (Graph/WavetableLibrary.h): every .flac in
# Resources/Wavetables, played by name by an Oscillator ("table" in a patch),
# with index.json giving their order, category and one-line description.
file(GLOB GALLIUM_WAVETABLES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Wavetables/*.flac")
juce_add_binary_data(GalliumWavetables
    HEADER_NAME GalliumWavetables.h
    NAMESPACE   GalliumWavetables
    SOURCES
        Resources/Wavetables/index.json
        ${GALLIUM_WAVETABLES}
)
set_target_properties(GalliumWavetables PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

# Windows and macOS play MP3s by themselves. On Linux, JUCE's own reader does,
# so that a patch with one in it plays the same everywhere.
set(GALLIUM_JUCE_MP3 $<BOOL:$<PLATFORM_ID:Linux>>)

add_subdirectory(Source)

# -----------------------------------------------------------------------------
# Developer tools and tests (docs/dev/TESTING.md): gallium-render, which plays a
# patch offline into a WAV file, and the audio regression tests built on it
# (run with ctest, or scripts/test.sh / scripts/test.bat). Off by default so
# the everyday plugin build compiles nothing extra.
# -----------------------------------------------------------------------------
option(GALLIUM_BUILD_TOOLS "Build gallium-render and the audio tests. See docs/dev/TESTING.md." OFF)
if(GALLIUM_BUILD_TOOLS)
    add_subdirectory(tools/render)
    enable_testing()
    add_subdirectory(tests)
endif()

target_compile_definitions(Gallium
    PUBLIC
        GALLIUM_VERSION="${Gallium_VERSION}"   # written into saved projects and patches
        JUCE_WEB_BROWSER=0
        JUCE_LOAD_CURL_SYMBOLS_LAZILY=1        # see GALLIUM_USE_CURL
        JUCE_USE_MP3AUDIOFORMAT=${GALLIUM_JUCE_MP3}
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
)

target_link_libraries(Gallium
    PRIVATE
        GalliumBinaryData
        GalliumDemos
        GalliumEffects
        GalliumSamples
        GalliumWavetables
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

if(GALLIUM_USE_CURL)
    target_link_options(Gallium PUBLIC "LINKER:--as-needed") # so that libcurl isn't needed after all
endif()
