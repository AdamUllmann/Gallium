#pragma once

#include "Sounds.h"

#include <vector>

namespace gallium::wavetables
{

/**
    Makes a wavetable from any sound: a voice, a chord, a growl, a drum loop.

    One wave is taken from each of `count` places along it. From a sound with a
    pitch each is one cycle, wherever the pitch has got to, turned to line up
    with the one before, so that moving through the table plays the sound's
    tone, slowed down or sped up, at any note. One without a pitch is cut into
    short loops instead.

    Every wave comes out about as loud: how the sound fades is for an Envelope.

    Returns `count` waves of Wavetable::waveSize samples, or none from silence.
    Different versions of Gallium may do this differently: it's done once, and
    what's saved is the table.
*/
std::vector<float> makeFromSound (const sounds::Audio& sound, int count = 64);

} // namespace gallium::wavetables
