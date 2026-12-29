#pragma once

/** gallium-render --wavetable-check: an Oscillator's wavetable
    (Source/Nodes/Wavetable.h, Source/Graph/WavetableLibrary.h): every harmonic
    at its level and nothing else at every pitch, how WT Position and WT Smooth
    move through it, the files it can come from, and saving it. Prints what's
    wrong; true if nothing is. */
bool checkWavetables();
