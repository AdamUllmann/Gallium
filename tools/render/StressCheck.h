#pragma once

/** gallium-render --stress SEED[:STEPS]: someone in a great hurry. Opens the
    built-in patches and adds, wires, sets and deletes things at random, with
    numbers no one would type, while keys are played and blocks of any size
    are asked for on another thread. What comes out has to be numbers, what's
    saved has to open again as it was, and nothing may crash: it's meant to be
    run in a build with sanitizers (docs/dev/TESTING.md). `threads` off plays
    each block between edits instead, which is the same every time for a seed. */
bool runStress (int seed, int steps, bool threads);
