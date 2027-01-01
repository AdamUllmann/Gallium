#pragma once

#include "../Nodes/OscillatorNode.h"

/**
    Adding an Oscillator's warps, putting them in another order and taking them
    out. What sets each one goes along with it: its number, its cable or its macro.

    Message thread. Cables may have changed afterwards, so the engine has to be
    told, as after any other edit.
*/
namespace gallium::warpedits
{

/** Adds one after the others. It does nothing until it's turned. False if there's no room. */
bool add (OscillatorNode& osc, Warps::Mode mode);

/** Makes it another kind. It goes on doing as much, or nothing if it did nothing. */
void change (OscillatorNode& osc, int index, Warps::Mode mode);

/** Puts it where `to` is now. The ones in between move up or down. */
void move (OscillatorNode& osc, int from, int to);

void remove (OscillatorNode& osc, int index);

/** What to add next: the first kind it hasn't got. */
Warps::Mode suggest (const OscillatorNode& osc);

} // namespace gallium::warpedits
