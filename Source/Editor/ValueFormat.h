#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/*
    How a parameter's value reads in its value box: as few digits as say
    something, and the unit a musician would use. 440 Hz, 1.20 kHz, 12.5 ms,
    1.50 s, 0.71 Q, rather than every slider showing as many decimals as its
    step allows.

    Only the text changes. The slider's value, range and step are untouched,
    and typing still works in either unit ("1.2k", "1200", "1.5 s", "1500").

    toText() takes the slider's own suffix (" Hz", " ms", ...) so a node keeps
    saying which unit its parameter is in; an unknown suffix gets the generic
    rule (three significant digits) and is shown as it is.
*/
namespace gallium::editor::valueformat
{
    /** Decimals that give about three significant digits, never more than `most`. */
    inline int decimalsFor (double magnitude, int most = 2)
    {
        magnitude = std::abs (magnitude);
        if (magnitude >= 100.0) return 0;
        if (magnitude >= 10.0)  return juce::jmin (1, most);
        return most;
    }

    inline juce::String number (double v, int decimals)
    {
        // "-0" reads as a glitch; a value that rounds to zero is just 0.
        const double scale = std::pow (10.0, decimals);
        if (std::round (v * scale) == 0.0)
            v = 0.0;
        // Asked for no decimals, juce::String gives up to six digits instead ("562.97").
        if (decimals <= 0 && std::abs (v) < 1.0e15)
            return juce::String ((juce::int64) std::llround (v));
        return juce::String (v, decimals);
    }

    /** `interval` is the slider's step: a slider that only moves in whole steps shows whole numbers in its own unit. */
    inline juce::String toText (double v, const juce::String& suffix, double interval)
    {
        const auto unit = suffix.trim();
        const bool whole = interval >= 1.0;

        if (unit == "Hz")
        {
            if (std::abs (v) >= 1000.0)
                return number (v / 1000.0, std::abs (v) >= 10000.0 ? 1 : 2) + " kHz";
            return number (v, whole ? 0 : decimalsFor (v)) + " Hz";
        }

        if (unit == "ms")
        {
            if (std::abs (v) >= 1000.0)
                return number (v / 1000.0, 2) + " s";
            return number (v, whole ? 0 : decimalsFor (v, 1)) + " ms";
        }

        if (unit == "dB")
            return number (v, whole ? 0 : 1) + " dB";

        if (unit.isEmpty())
            return number (v, whole ? 0 : decimalsFor (v));

        return number (v, whole ? 0 : decimalsFor (v)) + suffix;
    }

    /** Reads what someone typed into a value box back as a value in the slider's own unit. */
    inline double fromText (const juce::String& typed, const juce::String& suffix)
    {
        const auto unit = suffix.trim().toLowerCase();
        const auto text = typed.trim().toLowerCase().removeCharacters (" ");
        const double v = text.retainCharacters ("0123456789.-").getDoubleValue();

        if (unit == "hz" && (text.endsWith ("k") || text.endsWith ("khz")))
            return v * 1000.0;

        if (unit == "ms" && text.endsWith ("s") && ! text.endsWith ("ms"))
            return v * 1000.0;

        return v;
    }
}
