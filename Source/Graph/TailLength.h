#pragma once

#include "NodeGraph.h"

namespace gallium
{

/**
    How long a patch can go on sounding after its input stops and its notes
    are let go, in seconds -- what GalliumAudioProcessor reports to the host
    as its tail, so a DAW doesn't cut off a reverb or an echo when it stops,
    bounces or freezes a track.

    Worked out on the message thread from the patch, following the sound
    from the Audio Output back along the cables that carry it (a filter's or
    a delay's audio input, a Math node's operands -- not modulation inputs
    like a cutoff or a delay time):

      - the host's audio input stops at once; MIDI values (pitch, velocity,
        CCs) hold, like a constant; an Oscillator playing notes lasts as
        long as its voice, or its Volume envelope;
      - an Envelope adds its release; a Delay its time (a Delay closing a
        feedback loop: its time for every repeat until the loop's gain has
        taken it 60 dB down, or 20 repeats if the gain can't be told); a
        Feedback node its time per repeat until 60 dB down; a sample its
        length; a filter 0.05 s of ringing;
      - a multiply lasts as long as the shorter of its two inputs (a VCA:
        silent once the envelope is); anything else as long as its longest;
      - a free-running Oscillator, Random or Sampler, or an Envelope its own
        clock triggers, never stops -- if one reaches the output that way,
        the patch plays without input and its tail is unlimited (infinity).

    A value set by a macro counts at whichever end of the macro's range
    gives the longer tail, so automating a macro can't make the reported
    tail too short. A value driven by a cable counts at the largest value
    that signal can reach, worked out through Oscillators, Envelopes,
    Random, Range and Math add/subtract/multiply nodes (an LFO swinging a
    delay time, say) -- or at the node's maximum if it can't be. It errs
    long: a host processing a little silence costs little, a cut-off tail
    is audible. Capped at maxTailSeconds. `why`, if given, gets a line per
    node that adds to it. tests/audio/run.py --tail checks the estimate
    against how long the test patches actually ring.
*/
double estimateTailSeconds (const NodeGraph& graph, juce::StringArray* why = nullptr);

/** True if the patch can make sound with no notes and no input -- a
    free-running oscillator or noise reaching the output without passing
    through a multiply by something the host drives (a note's envelope, the
    input) -- like a self-playing drum machine. Its tail is unlimited:
    estimateTailSeconds() returns infinity, which tells a VST3 host never to
    stop processing it for lack of input. Errs towards true. */
bool playsWithoutInput (const NodeGraph& graph);

constexpr double maxTailSeconds = 30.0;

} // namespace gallium
