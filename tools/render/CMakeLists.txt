# gallium-render: plays a patch offline into a WAV file (see main.cpp, and
# docs/dev/TESTING.md). Built from the same sources as the plugin, so it sounds
# exactly like it. Only built with -DGALLIUM_BUILD_TOOLS=ON, so the everyday
# plugin build stays as fast as before.
juce_add_console_app(GalliumRender PRODUCT_NAME "gallium-render")
set_target_properties(GalliumRender PROPERTIES OUTPUT_NAME "gallium-render")
juce_generate_juce_header(GalliumRender)

target_sources(GalliumRender PRIVATE main.cpp ArpCheck.cpp FilterCheck.cpp KeepCheck.cpp KeysCheck.cpp LayoutCheck.cpp ListenCheck.cpp LoudCheck.cpp MacroCheck.cpp MoveCheck.cpp OffCheck.cpp PackCheck.cpp RealtimeCheck.cpp ResampleCheck.cpp SoundsCheck.cpp TextCheck.cpp StressCheck.cpp TuneCheck.cpp UnisonCheck.cpp UpdateCheck.cpp VoicesCheck.cpp WarpCheck.cpp WavetableCheck.cpp ${GALLIUM_SOURCES})

# --rt-check (RealtimeCheck.cpp): replaces malloc & co. on Linux, and names
# the functions in its stack traces.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(GalliumRender PRIVATE -rdynamic)
    target_link_libraries(GalliumRender PRIVATE ${CMAKE_DL_LIBS})
endif()
target_include_directories(GalliumRender PRIVATE ${GALLIUM_SOURCE_DIR})

target_compile_definitions(GalliumRender
    PRIVATE
        JucePlugin_Name="Gallium"
        GALLIUM_VERSION="${Gallium_VERSION}"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_USE_MP3AUDIOFORMAT=${GALLIUM_JUCE_MP3}
        JUCE_STRICT_REFCOUNTEDPOINTER=1
)

target_link_libraries(GalliumRender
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
        juce::juce_recommended_warning_flags
)

# Where the executable ended up, for scripts/test.sh and scripts/test.bat
# (the folder differs between generators and configurations).
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/gallium-render-$<CONFIG>.txt"
              CONTENT "$<TARGET_FILE:GalliumRender>")
