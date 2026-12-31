#pragma once

/** gallium-render --move-check: what right-clicking a knob adds to move it
    (Graph/Modulation.h), on every knob of every built-in patch: the right
    nodes, wired up, clear of the others and of voice boxes that aren't theirs,
    with everything that was there left as it was. And that an LFO takes a knob
    all the way from one end of its Range to the other, and an Envelope up from
    where it was. Prints what's wrong; true if nothing is. */
bool checkMoving();
