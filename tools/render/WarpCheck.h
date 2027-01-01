#pragma once

/** gallium-render --warp-check: that an Oscillator's Warps add nothing that isn't
    a harmonic, do nothing until they're turned, don't click, and are saved
    (Source/Nodes/Warps.h). Prints what's wrong; true if nothing is. */
bool checkWarps();
