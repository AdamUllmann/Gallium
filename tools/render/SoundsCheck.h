#pragma once

/** gallium-render --sounds-check: the audio files patches play
    (Source/Graph/Sounds.h), in a temporary folder: found by name, copied to the
    Sounds folder, held in a host's project, shared, missing, too big or
    impossible to copy. Prints what's wrong; true if nothing is. */
bool checkSounds();
