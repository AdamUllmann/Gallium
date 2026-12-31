#pragma once

/** gallium-render --keys-check: keys pressed on a MIDI In itself play like ones from
    outside, only there, and none can get stuck, whatever else is going on
    (Source/Nodes/MidiInNode.h). Prints what's wrong; true if nothing is. */
bool checkKeys();
