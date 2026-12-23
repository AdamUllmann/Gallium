#pragma once

/** gallium-render --macros-check: a macro can turn every input that takes a
    value, on every node, and lets go of it without a jump. Prints what's
    wrong; true if nothing is. */
bool checkMacros();
