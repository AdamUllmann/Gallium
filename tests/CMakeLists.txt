# Tests, run with ctest (or scripts/test.sh / scripts/test.bat). See docs/dev/TESTING.md.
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

# Each case sounds the same at several host block sizes.
add_test(NAME block-sizes
         COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/audio/run.py
                 --renderer $<TARGET_FILE:GalliumRender> --block-sweep)

# Saving each case's plugin state and reopening it changes nothing.
add_test(NAME state-roundtrip
         COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/audio/run.py
                 --renderer $<TARGET_FILE:GalliumRender> --roundtrip)

# A DAW project holding a patch from a newer Gallium keeps it intact here
# (docs/dev/COMPATIBILITY.md).
add_test(NAME newer-state
         COMMAND $<TARGET_FILE:GalliumRender> "${PROJECT_SOURCE_DIR}/demos/Instruments/Gallium Bloom.json" --newer-state-check)

# The built-in effects and the effect chain before Audio Out (Graph/EffectChain.h).
add_test(NAME effects
         COMMAND $<TARGET_FILE:GalliumRender> "${PROJECT_SOURCE_DIR}/demos/Instruments/Nylon Pluck.json" --effects-check --seed 1)

# Loading patches while another plays: no crash, and every macro keeps the
# value its patch saved (20 seconds of it).
add_test(NAME patch-switching
         COMMAND $<TARGET_FILE:GalliumRender> "${PROJECT_SOURCE_DIR}/demos/Instruments/Drum Kit.json" --switch-check)

# Patch packs: adding, listing, saving, their samples, and damaged or hostile files (Graph/PackLibrary.h).
# The patch must use nothing newer than file version 4, so the check can see a pack's sample raise it.
add_test(NAME packs
         COMMAND $<TARGET_FILE:GalliumRender> "${PROJECT_SOURCE_DIR}/demos/Instruments/Circuit Drums.json" --packs-check)

# Which notes an Arpeggiator plays, and exactly when (Nodes/ArpeggiatorNode.h).
add_test(NAME arpeggiator
         COMMAND $<TARGET_FILE:GalliumRender> --arp-check)

# Which notes an Audio to MIDI plays from what it hears, and exactly when (Nodes/AudioToMidiNode.h).
add_test(NAME audio-to-midi
         COMMAND $<TARGET_FILE:GalliumRender> --listen-check)

# Pitch Correction puts a sliding sine on every note of every key and scale, and nowhere else.
add_test(NAME pitch-correction
         COMMAND $<TARGET_FILE:GalliumRender> "${PROJECT_SOURCE_DIR}/demos/Effects/Pitch Correction.json" --tune-check)

# What Resample records is what it was made from, and stays up to date with it (Graph/Resample.h).
add_test(NAME resample
         COMMAND $<TARGET_FILE:GalliumRender> --resample-check)

# The audio files patches play: found, copied, kept in a project, shared and missed as they should be (Graph/Sounds.h).
add_test(NAME sounds
         COMMAND $<TARGET_FILE:GalliumRender> --sounds-check)

# An Oscillator's wavetable: every harmonic at its level and nothing else, no clicks as it moves, and the files it comes from (Nodes/Wavetable.h).
add_test(NAME wavetable
         COMMAND $<TARGET_FILE:GalliumRender> --wavetable-check)

# How many notes Poly plays at once, and which gives way (Nodes/OscillatorNode.h, Nodes/SamplerNode.h).
add_test(NAME poly-voices
         COMMAND $<TARGET_FILE:GalliumRender> --voices-check)

# Unison, and the stereo cables it needs: as loud as one copy, even on both sides, and the same through any node (Nodes/Unison.h).
add_test(NAME unison
         COMMAND $<TARGET_FILE:GalliumRender> --unison-check)

# An Oscillator's Warps: no aliasing, nothing until they're turned, no clicks (Nodes/Warps.h).
add_test(NAME warps
         COMMAND $<TARGET_FILE:GalliumRender> --warp-check)

# What's added to move a knob, on every knob of every built-in patch (Graph/Modulation.h).
add_test(NAME moving-knobs
         COMMAND $<TARGET_FILE:GalliumRender> --move-check)

# What's made of the page that says which version is the latest (Editor/UpdateChecker.h). Nothing goes online.
add_test(NAME update-notice
         COMMAND $<TARGET_FILE:GalliumRender> --update-check)

# What Keep that remembers is what was heard (HeardLately.h).
add_test(NAME keep-that
         COMMAND $<TARGET_FILE:GalliumRender> --keep-check)

# A macro turns every input of every node, and lets go of it without a jump (InputPort::releaseMacro()).
add_test(NAME macros
         COMMAND $<TARGET_FILE:GalliumRender> --macros-check)

# A Filter sounds the way the curve on its node says, and the curve follows its Cutoff.
add_test(NAME filter
         COMMAND $<TARGET_FILE:GalliumRender> --filter-check)

# Applying a patch's own text changes nothing, and voice boxes keep their nodes (Graph/Arrange.h).
add_test(NAME text-view
         COMMAND $<TARGET_FILE:GalliumRender> --text-check)

# Nothing on a node lies over anything else, in every form it has and every skin, and no nodes of a built-in patch lie over each other (Editor/NodeComponent.h).
add_test(NAME layout
         COMMAND $<TARGET_FILE:GalliumRender> --layout-check)

# Keys pressed on a MIDI In itself play there, and none can get stuck (Nodes/MidiInNode.h).
add_test(NAME keys
         COMMAND $<TARGET_FILE:GalliumRender> --keys-check)

# A node that's turned off gets out of the way, without a click, and turned on again it's as if it had never been (Node::off in Graph/Node.h).
add_test(NAME off
         COMMAND $<TARGET_FILE:GalliumRender> --off-check)

# Editing at random, and opening damaged patches, while playing: no crash, and what's saved opens as it was.
add_test(NAME random-edits
         COMMAND $<TARGET_FILE:GalliumRender> --stress 1:3000 --one-thread)

# The tail each case reports to hosts lasts until its sound has died away.
add_test(NAME tail-length
         COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/audio/run.py
                 --renderer $<TARGET_FILE:GalliumRender> --tail)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # The audio thread never allocates, frees or locks (gallium-render --rt-check, Linux only).
    add_test(NAME realtime-safety
             COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/audio/run.py
                     --renderer $<TARGET_FILE:GalliumRender> --rt)

    # No case got more than 15% more expensive (instruction counts, needs valgrind).
    find_program(GALLIUM_VALGRIND valgrind)
    if(GALLIUM_VALGRIND)
        add_test(NAME cpu
                 COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/audio/run.py
                         --renderer $<TARGET_FILE:GalliumRender> --cpu --cpu-out ${CMAKE_CURRENT_BINARY_DIR}/cpu-counts.json)
    endif()
endif()
