#pragma once

/** gallium-render --voices-check: how many notes Poly plays at once
    (OscillatorNode's and SamplerNode's getPolyVoices()), which note gives way
    when there are more, and that a patch that doesn't say plays 8, as every
    one did before it could. Prints what's wrong; true if nothing is. */
bool checkVoices();
