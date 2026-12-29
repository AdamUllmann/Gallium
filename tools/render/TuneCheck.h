#pragma once

#include <juce_core/juce_core.h>

/** gallium-render --tune-check: Pitch Correction, the built-in effect and the
    patch laid out on the canvas. A sine slides through every key and scale, up
    and down, and every note of the scale has to come out of it, in tune. */
bool checkTuning (const juce::String& patchText);
