#pragma once

/** gallium-render --text-check: applying a patch's own text changes nothing,
    and text on its own keeps each voice box's nodes in it. Tries every demo
    patch. Prints what's wrong; true if nothing is. */
bool checkText();
