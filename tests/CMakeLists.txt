# Tests, run with ctest (or scripts/test.sh / scripts/test.bat). See docs/TESTING.md.
find_package(Python3 COMPONENTS Interpreter)
if(NOT Python3_Interpreter_FOUND)
    message(WARNING "Python 3 not found: the audio tests won't be registered with ctest (gallium-render still builds).")
    return()
endif()

# Every patch in demos/ loads.
add_test(NAME demos-load
         COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/audio/run.py
                 --renderer $<TARGET_FILE:GalliumRender> --load-check-all)

# Each case in tests/audio/cases.json still sounds like its reference.
add_test(NAME audio-regression
         COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/audio/run.py
                 --renderer $<TARGET_FILE:GalliumRender>
                 --keep-audio ${CMAKE_CURRENT_BINARY_DIR}/audio-out)
