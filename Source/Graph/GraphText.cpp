#include "GraphText.h"
#include "Latency.h"
#include "Arrange.h"
#include "GraphState.h"
#include "NodeTypes.h"
#include "CanvasGeometry.h"
#include "TempoSync.h"

#include <algorithm>
#include <map>
#include <optional>
#include <unordered_map>
#include <utility>

#include "../Nodes/ArpeggiatorNode.h"
#include "../Nodes/AudioToMidiNode.h"
#include "../Nodes/AudioInputNode.h"
#include "../Nodes/AudioOutputNode.h"
#include "../Nodes/ConstantNode.h"
#include "../Nodes/CommentNode.h"
#include "../Nodes/DelayNode.h"
#include "../Nodes/FeedbackNode.h"
#include "../Nodes/FilterNode.h"
#include "../Nodes/GraphIONodes.h"
#include "../Nodes/MathNode.h"
#include "../Nodes/OscillatorNode.h"
#include "../Nodes/RandomNode.h"
#include "../Nodes/RangeNode.h"
#include "../Nodes/EnvelopeNode.h"
#include "../Nodes/MidiInNode.h"
#include "MidiMigration.h"
#include "../Nodes/SamplerNode.h"
#include "Recordings.h"
#include "Sounds.h"
#include "WavetableLibrary.h"
#include "../Nodes/ShaperNode.h"
#include "../Nodes/SubgraphNode.h"
#include "../Nodes/VisualizerNode.h"

namespace gallium
{

namespace
{
    // A Shaper's "curve", in ShaperNode::Curve's order.
    constexpr const char* shaperCurveNames[] = { "soft", "tube", "hard", "fold" };

    // An Oscillator's Unison: in the order of Unison::Spacing and Unison::Stack.
    constexpr const char* spacingNames[] = { "smooth", "even", "close", "random" };
    constexpr const char* warpNames[] = { "none", "bend", "sync", "mirror", "squeeze", "steps" };
    static_assert (std::size (warpNames) == Warps::numModes);
    constexpr const char* stackNames[] = { "none", "octaveup", "fifthandoctave", "twooctaves", "octavebelow" };

    /** In the order of OscillatorNode::shownSockets. */
    std::array<const InputPort*, 5> unisonInputsOf (const OscillatorNode& osc)
    {
        return { &osc.spreadInput, &osc.widthInput, &osc.blendInput, &osc.tableSpreadInput, &osc.phaseSpreadInput };
    }

    /** A socket for a warp it hasn't got. */
    bool isUnusedWarp (const Node& node, const InputPort& in)
    {
        const auto* osc = dynamic_cast<const OscillatorNode*> (&node);
        return osc != nullptr && std::find (osc->warpInputs.begin() + osc->getNumWarps(), osc->warpInputs.end(), &in) != osc->warpInputs.end();
    }

    /** A setting for Unison that needn't be saved: there isn't any, and it's as it comes. */
    bool isUnusedUnisonInput (const OscillatorNode& osc, const InputPort& in)
    {
        const std::pair<const InputPort*, float> defaults[] {
            { &osc.spreadInput, OscillatorNode::defaultSpread }, { &osc.widthInput, OscillatorNode::defaultWidth },
            { &osc.blendInput, OscillatorNode::defaultBlend }, { &osc.tableSpreadInput, 0.0f },
            { &osc.phaseSpreadInput, OscillatorNode::defaultPhaseSpread } };
        for (const auto& [port, usual] : defaults)
            if (port == &in)
                return juce::exactlyEqual (in.constantValue.load(), usual) && (osc.getUnison() == 1 || (port == &osc.tableSpreadInput && ! osc.hasTable()));
        return false;
    }

    juce::String normaliseKey (const juce::String& key)
    {
        return key.toLowerCase().removeCharacters (" _-");
    }

    // Hand-rolled rather than leaning on juce::Colour::toString()/fromString()
    // (whose exact byte order/format isn't something worth staking a JSON
    // schema on from memory) or juce::String::getHexValue32() (a specific
    // overload this code would rather not depend on sight-unseen) -- both
    // directions here use nothing but plain character comparisons, so
    // there's no ambiguity left to get wrong.
    int hexDigitValue (juce::juce_wchar c)
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return 0;
    }

    juce::String colourToHexString (juce::Colour c)
    {
        auto byteToHex = [] (juce::uint8 b) -> juce::String
        {
            const char digits[] = "0123456789abcdef";
            juce::String s;
            s += digits[(b >> 4) & 0xF];
            s += digits[b & 0xF];
            return s;
        };
        return "#" + byteToHex (c.getRed()) + byteToHex (c.getGreen()) + byteToHex (c.getBlue());
    }

    juce::Colour colourFromHexString (const juce::String& hex, juce::Colour fallback)
    {
        auto s = hex.startsWith ("#") ? hex.substring (1) : hex;
        if (s.length() != 6)
            return fallback;

        auto byte = [&] (int index) -> juce::uint8
        {
            return (juce::uint8) (hexDigitValue (s[index]) * 16 + hexDigitValue (s[index + 1]));
        };
        return juce::Colour (byte (0), byte (2), byte (4));
    }

    // Works for both vector<unique_ptr<InputPort>> and vector<unique_ptr<OutputPort>> --
    // both port types have a public `name` member.
    template <typename PortVector>
    int findPortIndexByName (const PortVector& ports, const juce::String& name)
    {
        for (int i = 0; i < (int) ports.size(); ++i)
            if (ports[(size_t) i]->name.equalsIgnoreCase (name))
                return i;
        return -1;
    }

    /** An input by its name, or by what else the node calls it: "Phase", "FM" or "Phase (FM)". */
    int findInputIndexByName (const Node& node, const juce::String& name)
    {
        if (const int index = findPortIndexByName (node.inputs, name); index >= 0)
            return isUnusedWarp (node, *node.inputs[(size_t) index]) ? -1 : index;
        for (int i = 0; i < (int) node.inputs.size(); ++i)
            if (const auto& in = *node.inputs[(size_t) i]; in.otherName.isNotEmpty()
                                                           && (in.otherName.equalsIgnoreCase (name) || in.getLabel().equalsIgnoreCase (name)))
                return i;
        return -1;
    }

    juce::String midiSourceToText (MidiSourceType type, int ccNumber)
    {
        switch (type)
        {
            case MidiSourceType::noteFrequencyHz:    return "midi";
            case MidiSourceType::noteNumber:         return "midi:note";
            case MidiSourceType::velocity:           return "midi:velocity";
            case MidiSourceType::pitchBendSemitones: return "midi:pitchbend";
            case MidiSourceType::modWheel:            return "midi:modwheel";
            case MidiSourceType::channelPressure:     return "midi:pressure";
            case MidiSourceType::controller:          return "midi:cc" + juce::String (ccNumber);
        }
        return "midi";
    }

    bool applyPropertyToPort (InputPort& port, const juce::var& value, const juce::String& context, juce::String& error)
    {
        if (value.isString())
        {
            const juce::String s = value.toString();

            if (s.equalsIgnoreCase ("midi"))
            {
                port.mode = InputSourceMode::midi;
                port.midiType = MidiSourceType::noteFrequencyHz;
                return true;
            }

            if (s.startsWithIgnoreCase ("midi:"))
            {
                const juce::String source = s.substring (5).trim().toLowerCase();

                if (source == "note" || source == "notenumber")
                    port.midiType = MidiSourceType::noteNumber;
                else if (source == "velocity")
                    port.midiType = MidiSourceType::velocity;
                else if (source == "pitchbend")
                    port.midiType = MidiSourceType::pitchBendSemitones;
                else if (source == "modwheel")
                    port.midiType = MidiSourceType::modWheel;
                else if (source == "pressure")
                    port.midiType = MidiSourceType::channelPressure;
                else if (source.startsWith ("cc"))
                {
                    auto numberPart = source.fromFirstOccurrenceOf ("cc", false, false);
                    if (numberPart.startsWith (":"))
                        numberPart = numberPart.substring (1);
                    port.midiType = MidiSourceType::controller;
                    port.midiControllerNumber = numberPart.trim().getIntValue();
                }
                else
                {
                    error = context + ": unknown midi source \"" + source
                          + "\" (try note, velocity, pitchbend, modwheel, pressure, or cc<N>).";
                    return false;
                }

                port.mode = InputSourceMode::midi;
                return true;
            }

            error = context + ": expected a number or a \"midi\" value, got \"" + s + "\".";
            return false;
        }

        if (value.isDouble() || value.isInt() || value.isInt64())
        {
            port.mode = InputSourceMode::constant;
            port.constantValue = (float) (double) value;
            return true;
        }

        error = context + ": property value must be a number or a midi string.";
        return false;
    }

    bool applyNodeProperty (Node& node, const juce::String& rawKey, const juce::var& value, juce::String& error)
    {
        const juce::String key = normaliseKey (rawKey);
        const juce::String context = "Node \"" + node.id + "\" property \"" + rawKey + "\"";

        // An Arpeggiator's Rate is written as the note length it is ("1/16").
        if (auto* arp = dynamic_cast<ArpeggiatorNode*> (&node); arp != nullptr && key == "rate" && value.isString())
            if (const double length = TempoSync::lengthFromText (value.toString()); length > 0.0)
            {
                arp->rateInput.mode = InputSourceMode::constant;
                arp->rateInput.constantValue = (float) ArpeggiatorNode::rateForLength (length);
                return true;
            }

        // An Oscillator's "phase" is its Start Phase, which had that name until
        // 0.1.4. The socket called Phase now has no number of its own to write.
        if (auto* osc = dynamic_cast<OscillatorNode*> (&node); osc != nullptr && key == "phase")
            return applyPropertyToPort (osc->startPhaseInput, value, context, error);

        // How much there is of a warp, back to where it does nothing: see withThoseBackToNormal().
        if (auto* osc = dynamic_cast<OscillatorNode*> (&node); osc != nullptr && value.isVoid())
            for (size_t i = 0; i < osc->warpInputs.size(); ++i)
                if (key == normaliseKey (osc->warpInputs[i]->name))
                {
                    osc->warpInputs[i]->constantValue = Warps::neutral (osc->getWarps()[i]);
                    return true;
                }

        // Generic: does this key match one of the node's own input port names?
        // (Not a MIDI socket: it only ever takes a connection, and "midi"
        // is also the old Sampler/Envelope switch it replaces, handled below.)
        for (auto& in : node.inputs)
            if (! in->acceptsMidi && normaliseKey (in->name) == key)
                return applyPropertyToPort (*in, value, context, error);

        if (key == "off" && node.canBeOff())
        {
            node.off = (bool) value;
            return true;
        }

        // Node-type-specific properties that aren't ports.
        // (ConstantNode's "value" used to be handled here as a special
        // case, back when it was a bare atomic float rather than a real
        // InputPort -- see ConstantNode.h. Now that it's an InputPort named
        // "Value", the generic port-matching loop above already handles it,
        // the same way every other node's own named inputs are handled,
        // and unlike the old special case it also naturally supports macro
        // mode: "value" being present or absent among applied properties
        // here was never enough to distinguish the two anyway, since a
        // macro attachment is represented separately under "macros"[]
        // .targets, not as a properties entry at all -- see
        // serializeMacros() and this same generic loop's own macro case.)
        if (auto* osc = dynamic_cast<OscillatorNode*> (&node))
        {
            if (key == "waveform")
            {
                const auto w = value.toString().toLowerCase();
                if (w == "sine")     { osc->setWaveform (OscillatorNode::Waveform::sine);     return true; }
                if (w == "saw")      { osc->setWaveform (OscillatorNode::Waveform::saw);      return true; }
                if (w == "square")   { osc->setWaveform (OscillatorNode::Waveform::square);   return true; }
                if (w == "triangle") { osc->setWaveform (OscillatorNode::Waveform::triangle); return true; }
                if (w == "custom")
                {
                    if (! osc->hasCustomWave())
                        osc->setCustomWave (CustomWave::basicShape (0)); // until its "wave" arrives
                    osc->setWaveform (OscillatorNode::Waveform::custom);
                    return true;
                }
                if (w == "wavetable")
                {
                    if (osc->getTable() == nullptr && osc->getTableName().isEmpty())
                        osc->setTable (wavetables::defaultName(), false); // until its "table" arrives
                    osc->setWaveform (OscillatorNode::Waveform::wavetable);
                    return true;
                }
                error = context + ": unknown waveform \"" + value.toString() + "\" (try sine, saw, square, triangle, custom, or wavetable).";
                return false;
            }

            if (key == "table" || key == "packtable")
            {
                if (value.isString())
                {
                    osc->setTable (value.toString(), key == "packtable");
                    return true;
                }
                if (key == "table" && osc->setTableWaves (value))
                    return true;
                error = context + ": \"table\" should be a wavetable's name, or a list of waves, each a list of numbers (one cycle, -1 to 1).";
                return false;
            }

            if (key == "wave")
            {
                // A custom shape: CustomWave::numPoints numbers from -1 to 1
                // over one cycle. Any other count is stretched to fit.
                const auto* points = value.getArray();
                if (points == nullptr || points->isEmpty())
                {
                    error = context + ": \"wave\" should be a list of numbers (one cycle, -1 to 1).";
                    return false;
                }
                CustomWave::Shape shape {};
                const int count = points->size();
                for (int i = 0; i < CustomWave::numPoints; ++i)
                {
                    const double pos = (double) i * count / CustomWave::numPoints;
                    const int a = (int) pos;
                    const double frac = pos - a;
                    const double va = (double) (*points)[a % count];
                    const double vb = (double) (*points)[(a + 1) % count];
                    shape[(size_t) i] = (float) juce::jlimit (-1.0, 1.0, va + (vb - va) * frac);
                }
                osc->setCustomWave (shape);
                return true;
            }

            if (key == "freqmode")
            {
                const auto m = value.toString().toLowerCase();
                if (m == "hz")  { osc->setFrequencyMode (OscillatorNode::FrequencyMode::hz);  return true; }
                if (m == "bpm") { osc->setFrequencyMode (OscillatorNode::FrequencyMode::bpm); return true; }
                error = context + ": unknown freqmode \"" + value.toString() + "\" (try hz or bpm).";
                return false;
            }

            if (key == "notelength") // after "freqmode", which starts it afresh
            {
                if (const double length = (double) value; length > 0.0) osc->chooseNoteLength (length);
                return true;
            }

            if (key == "syncstraight") { osc->setSyncStraight ((bool) value); return true; }
            if (key == "synctriplet")  { osc->setSyncTriplet ((bool) value);  return true; }
            if (key == "syncdotted")   { osc->setSyncDotted ((bool) value);   return true; }
            if (key == "followlivetempo") { osc->setFollowLiveTempo ((bool) value); return true; }
            if (key == "fullrange") { osc->setFullRange ((bool) value); return true; }
            if (key == "poly") { osc->setPolyMode ((bool) value); return true; }
            if (key == "voices") { osc->setPolyVoices ((int) value); return true; }
            if (key == "unison") { osc->setUnison ((int) value); return true; }
            if (key == "sockets")
            {
                juce::uint32 shown = 0;
                for (int i = 0; i < value.size(); ++i)
                    for (size_t k = 0; k < unisonInputsOf (*osc).size(); ++k)
                        if (normaliseKey (value[i].toString()) == normaliseKey (unisonInputsOf (*osc)[k]->name))
                            shown |= (juce::uint32) 1 << k;
                osc->shownSockets = shown;
                return true;
            }
            if (key == "warps") // before "warp1" and so on: see applyNodeProperties()
            {
                const juce::StringArray names (warpNames, (int) std::size (warpNames));
                OscillatorNode::WarpModes modes {};
                const auto before = osc->getWarps();
                if (! value.isArray() || value.size() > Warps::most)
                {
                    error = context + ": \"warps\" is a list of up to " + juce::String (Warps::most) + ", such as [\"bend\", \"sync\"].";
                    return false;
                }
                for (int i = 0; i < value.size(); ++i)
                {
                    const int m = names.indexOf (value[i].toString().toLowerCase().trim());
                    if (m < 1)
                    {
                        error = context + ": unknown warp \"" + value[i].toString() + "\" (try " + names.joinIntoString (", ", 1) + ").";
                        return false;
                    }
                    modes[(size_t) i] = (Warps::Mode) m;
                    if (before[(size_t) i] == Warps::Mode::none) // a new one does nothing until it's told how much
                        osc->warpInputs[(size_t) i]->constantValue = Warps::neutral (modes[(size_t) i]);
                }
                osc->setWarps (modes);
                for (size_t i = (size_t) value.size(); i < osc->warpInputs.size(); ++i) // nothing goes on moving one that isn't there
                {
                    osc->warpInputs[i]->mode = InputSourceMode::constant;
                    osc->warpInputs[i]->sourceNode = nullptr;
                    osc->warpInputs[i]->macroSource = nullptr;
                }
                return true;
            }
            if (key == "spacing" || key == "stack")
            {
                const auto name = value.toString().toLowerCase().removeCharacters (" -_");
                const juce::StringArray names (key == "spacing" ? juce::StringArray (spacingNames, (int) std::size (spacingNames)) : juce::StringArray (stackNames, (int) std::size (stackNames)));
                const int chosen = names.indexOf (name);
                if (chosen < 0)
                {
                    error = context + ": unknown " + key + " \"" + value.toString() + "\" (try " + names.joinIntoString (", ") + ").";
                    return false;
                }
                if (key == "spacing") osc->setSpacing ((Unison::Spacing) chosen);
                else                  osc->setStack ((Unison::Stack) chosen);
                return true;
            }
        }
        else if (auto* delayNode = dynamic_cast<DelayNode*> (&node))
        {
            if (key == "timemode")
            {
                const auto m = value.toString().toLowerCase();
                if (m == "ms" || m == "milliseconds") { delayNode->setTimeMode (DelayNode::TimeMode::milliseconds); return true; }
                if (m == "bpm")                       { delayNode->setTimeMode (DelayNode::TimeMode::bpm);          return true; }
                if (m == "samples")                   { delayNode->setTimeMode (DelayNode::TimeMode::samples);      return true; }
                error = context + ": unknown timemode \"" + value.toString() + "\" (try ms, bpm, or samples).";
                return false;
            }

            if (key == "notelength") // after "timemode", which starts it afresh
            {
                if (const double length = (double) value; length > 0.0) delayNode->chooseNoteLength (length);
                return true;
            }

            if (key == "syncstraight") { delayNode->setSyncStraight ((bool) value); return true; }
            if (key == "synctriplet")  { delayNode->setSyncTriplet ((bool) value);  return true; }
            if (key == "syncdotted")   { delayNode->setSyncDotted ((bool) value);   return true; }
            if (key == "followlivetempo") { delayNode->setFollowLiveTempo ((bool) value); return true; }
        }
        else if (auto* randomNode = dynamic_cast<RandomNode*> (&node))
        {
            if (key == "timemode")
            {
                const auto m = value.toString().toLowerCase();
                if (m == "samples")                   { randomNode->setTimeMode (RandomNode::TimeMode::samples);      return true; }
                if (m == "ms" || m == "milliseconds") { randomNode->setTimeMode (RandomNode::TimeMode::milliseconds); return true; }
                if (m == "hz")                        { randomNode->setTimeMode (RandomNode::TimeMode::hz);           return true; }
                if (m == "bpm")                       { randomNode->setTimeMode (RandomNode::TimeMode::bpm);          return true; }
                error = context + ": unknown timemode \"" + value.toString() + "\" (try samples, ms, hz, or bpm).";
                return false;
            }

            if (key == "glide")
            {
                const auto g = value.toString().toLowerCase().removeCharacters (" -_/");
                if (g == "linear")    { randomNode->setGlideShape (RandomNode::GlideShape::linear);    return true; }
                if (g == "easein")    { randomNode->setGlideShape (RandomNode::GlideShape::easeIn);    return true; }
                if (g == "easeout")   { randomNode->setGlideShape (RandomNode::GlideShape::easeOut);   return true; }
                if (g == "easeinout") { randomNode->setGlideShape (RandomNode::GlideShape::easeInOut); return true; }
                error = context + ": unknown glide \"" + value.toString() + "\" (try linear, easein, easeout, or easeinout).";
                return false;
            }

            if (key == "notelength")
            {
                const double length = (double) value;
                if (length > 0.0) randomNode->setAnchoredLength (length);
                return true;
            }

            if (key == "syncstraight") { randomNode->setSyncStraight ((bool) value); return true; }
            if (key == "synctriplet")  { randomNode->setSyncTriplet ((bool) value);  return true; }
            if (key == "syncdotted")   { randomNode->setSyncDotted ((bool) value);   return true; }
        }
        else if (auto* math = dynamic_cast<MathNode*> (&node))
        {
            if (key == "operation")
            {
                const auto op = value.toString().toLowerCase();
                if (op == "add")      { math->setOperation (MathNode::Operation::add);      return true; }
                if (op == "subtract") { math->setOperation (MathNode::Operation::subtract); return true; }
                if (op == "multiply") { math->setOperation (MathNode::Operation::multiply); return true; }
                if (op == "divide")   { math->setOperation (MathNode::Operation::divide);   return true; }
                if (op == "modulo")   { math->setOperation (MathNode::Operation::modulo);   return true; }
                if (op == "power")    { math->setOperation (MathNode::Operation::power);    return true; }
                error = context + ": unknown operation \"" + value.toString() + "\".";
                return false;
            }
        }
        else if (auto* filter = dynamic_cast<FilterNode*> (&node))
        {
            if (key == "filtertype")
            {
                const auto t = value.toString().toLowerCase();
                if (t == "lowpass")  { filter->setType (FilterNode::Type::lowPass);  return true; }
                if (t == "highpass") { filter->setType (FilterNode::Type::highPass); return true; }
                if (t == "bandpass") { filter->setType (FilterNode::Type::bandPass); return true; }
                error = context + ": unknown filter type \"" + value.toString() + "\".";
                return false;
            }

            if (key == "slope")
            {
                const int db = (int) value;
                if (db == 6)  { filter->setSlope (FilterNode::Slope::db6);  return true; }
                if (db == 12) { filter->setSlope (FilterNode::Slope::db12); return true; }
                if (db == 18) { filter->setSlope (FilterNode::Slope::db18); return true; }
                if (db == 24) { filter->setSlope (FilterNode::Slope::db24); return true; }
                error = context + ": \"slope\" must be 6, 12, 18, or 24 (dB/octave).";
                return false;
            }
        }
        else if (auto* shaper = dynamic_cast<ShaperNode*> (&node))
        {
            if (key == "curve")
            {
                const auto name = value.toString().toLowerCase();
                for (int i = 0; i < (int) std::size (shaperCurveNames); ++i)
                    if (name == shaperCurveNames[i])
                    {
                        shaper->setCurve ((ShaperNode::Curve) i);
                        return true;
                    }
                error = context + ": unknown curve \"" + value.toString() + "\" (soft, tube, hard or fold).";
                return false;
            }
        }
        else if (auto* midiIn = dynamic_cast<MidiInNode*> (&node))
        {
            if (key == "channel")   { midiIn->channel = juce::jlimit (0, 16, (int) value); return true; }
            if (key == "low")       { midiIn->lowNote = juce::jlimit (0, 127, (int) value); return true; }
            if (key == "high")      { midiIn->highNote = juce::jlimit (0, 127, (int) value); return true; }
            if (key == "transpose") { midiIn->transpose = juce::jlimit (MidiInNode::minTranspose, MidiInNode::maxTranspose, (int) value); return true; }
            if (key == "cc")        { midiIn->ccNumber = juce::jlimit (0, 127, (int) value); return true; }
            if (key == "values")    { midiIn->showValues = (bool) value; return true; }
        }
        else if (auto* arp = dynamic_cast<ArpeggiatorNode*> (&node))
        {
            if (key == "shape")
            {
                ArpeggiatorNode::Shape shape;
                if (ArpeggiatorNode::shapeFromText (value.toString(), shape)) { arp->setShape (shape); return true; }
                error = context + ": unknown shape \"" + value.toString() + "\" (try up, down, updown, asplayed, random, or pattern).";
                return false;
            }
            if (key == "pattern")
            {
                if (arp->patternFromText (value.toString())) return true;
                error = context + ": should be a word for each step, up to " + juce::String (ArpeggiatorNode::maxSteps)
                      + ": the rows it plays, 1 to " + juce::String (ArpeggiatorNode::numRows)
                      + ", joined with \"+\", each with \":n\" if it lasts n steps, or \"-\" for none (\"1 2 3:2 - 1+2+3\").";
                return false;
            }
            if (key == "velocities")
            {
                if (arp->velocitiesFromText (value.toString())) return true;
                error = context + ": should be a number from 0 to 100 for each step (\"100 60 80 60\").";
                return false;
            }
            if (key == "steps")   { arp->setSteps ((int) value); return true; } // after "pattern", which sets it too
            if (key == "restart") { arp->restartOnChord = (bool) value; return true; }
            if (key == "syncstraight") { arp->syncStraight = (bool) value; return true; }
            if (key == "synctriplet")  { arp->syncTriplet = (bool) value;  return true; }
            if (key == "syncdotted")   { arp->syncDotted = (bool) value;   return true; }
            if (key == "values")  { arp->showValues = (bool) value; return true; }
        }
        else if (auto* listener = dynamic_cast<AudioToMidiNode*> (&node))
        {
            if (key == "measure")
            {
                const auto text = value.toString().toLowerCase();
                if (text != "db" && text != "value")
                {
                    error = context + ": unknown measure \"" + value.toString() + "\" (try db or value).";
                    return false;
                }
                listener->measure = text == "db" ? AudioToMidiNode::Measure::level : AudioToMidiNode::Measure::value;
                return true;
            }
            if (key == "followpitch") { listener->followPitch = (bool) value; return true; }
            if (key == "key")
            {
                const int k = AudioToMidiNode::keyFromText (value.toString());
                if (k >= 0) { listener->key = k; return true; }
                error = context + ": unknown key \"" + value.toString() + "\" (try C, C#, D, ... B).";
                return false;
            }
            if (key == "scale")
            {
                AudioToMidiNode::Scale scale;
                if (AudioToMidiNode::scaleFromText (value.toString(), scale)) { listener->scale = scale; return true; }
                error = context + ": unknown scale \"" + value.toString() + "\" (try any, major, minor, or minorpentatonic).";
                return false;
            }
            if (key == "values") { listener->showValues = (bool) value; return true; }
        }
        else if (auto* env = dynamic_cast<EnvelopeNode*> (&node))
        {
            if (key == "midi") { env->followMidi = (bool) value; return true; }
            if (key == "restart") { env->restartOnEachNote = (bool) value; return true; }
            if (key == "attackcurve")  { env->attackCurve = juce::jlimit (-1.0f, 1.0f, (float) (double) value); return true; }
            if (key == "decaycurve")   { env->decayCurve = juce::jlimit (-1.0f, 1.0f, (float) (double) value); return true; }
            if (key == "releasecurve") { env->releaseCurve = juce::jlimit (-1.0f, 1.0f, (float) (double) value); return true; }
        }
        else if (auto* range = dynamic_cast<RangeNode*> (&node))
        {
            if (key == "zerotoone") { range->setFromZero ((bool) value); return true; }
            if (key == "log")
            {
                range->setLogMode ((bool) value);
                return true;
            }
        }
        else if (auto* note = dynamic_cast<CommentNode*> (&node))
        {
            if (key == "text") { note->text = value.toString(); return true; }
        }
        else if (auto* sampler = dynamic_cast<SamplerNode*> (&node))
        {
            // "speed" itself isn't handled here -- it's an ordinary
            // InputPort (see SamplerNode.h), picked up automatically by
            // the generic port-name loop above this function, the same
            // as any other node's modulatable input.
            if (key == "loop") { sampler->loop = (bool) value; return true; }
            if (key == "playonload") { sampler->playOnLoad = (bool) value; return true; }
            if (key == "gate") { sampler->playOnlyWhileMidiHeld = (bool) value; return true; }
            if (key == "midi") { sampler->followMidiPitch = (bool) value; return true; }
            if (key == "poly") { sampler->polyMode = (bool) value; return true; }
            if (key == "voices") { sampler->setPolyVoices ((int) value); return true; }
            if (key == "retrigger") { sampler->retriggerOnMidi = (bool) value; return true; }
            if (key == "file") { sampler->setSound (value.toString(), false); return true; }
            if (key == "packsample") { sampler->setSound (value.toString(), true); return true; }
            if (key == "sample") { sampler->loadBuiltIn (value.toString()); return true; }
            if (key == "recording")
            {
                // One this Gallium hasn't got (a patch pasted without it, say) is silent, like a missing file.
                const auto id = value.toString();
                if (const auto recording = recordings::find (id))
                {
                    sampler->setRecording (recording, id);
                    return true;
                }
                auto file = sounds::Reference::fromString (id, false);
                const auto sound = sounds::fetch (sounds::Kind::sound, file);
                sampler->setRecording (sounds::recordingOf (sound), sound != nullptr ? file.toString() : id);
                return true;
            }
            if (key == "root") { sampler->rootNote = juce::jlimit (0, 127, (int) value); return true; }
            if (key == "beats") { sampler->recordBeats = juce::jlimit (SamplerNode::minRecordBeats, SamplerNode::maxRecordBeats, (double) value); return true; }
            if (key == "take") { sampler->recordTake = (int) value; return true; }
        }
        else if (auto* gin = dynamic_cast<GraphInputNode*> (&node))
        {
            if (key == "name")    { gin->portName = value.toString(); return true; }
            if (key == "default") { gin->defaultValue = (float) (double) value; return true; }
            if (key == "order")   { gin->order = (int) value; return true; }
            if (key == "midi")    { gin->setMidi ((bool) value); return true; }
        }
        else if (auto* gout = dynamic_cast<GraphOutputNode*> (&node))
        {
            if (key == "name")  { gout->portName = value.toString(); return true; }
            if (key == "order") { gout->order = (int) value; return true; }
        }
        else if (dynamic_cast<SubgraphNode*> (&node) != nullptr)
        {
            // Consumed up front, before the node even exists -- see
            // parseGraphFromVar(). Accepted (and ignored) here so the
            // generic per-property loop doesn't reject it.
            if (key == "graph")
                return true;
            auto* sub = dynamic_cast<SubgraphNode*> (&node);
            if (key == "pernote") { sub->perNote = (bool) value; return true; }
            if (key == "voices")  { sub->voices = juce::jlimit (1, 64, (int) value); return true; }
            if (key == "restrike") { sub->restrike = (bool) value; return true; }
            if (key == "bypass")  { sub->off = (bool) value; return true; }
        }
        else if (auto* viz = dynamic_cast<VisualizerNode*> (&node))
        {
            if (key == "displaymode")
            {
                const auto m = value.toString().toLowerCase();
                if (m == "oscilloscope" || m == "scope") { viz->setDisplayMode (VisualizerNode::DisplayMode::oscilloscope); return true; }
                if (m == "spectrum" || m == "spectrogram") { viz->setDisplayMode (VisualizerNode::DisplayMode::spectrum); return true; }
                if (m == "vectorscope" || m == "vector")  { viz->setDisplayMode (VisualizerNode::DisplayMode::vectorscope); return true; }
                error = context + ": unknown displaymode \"" + value.toString() + "\" (try oscilloscope, spectrum, or vectorscope).";
                return false;
            }

            if (key == "oscupdatehz")    { viz->setOscUpdateHz ((float) (double) value);      return true; }
            if (key == "oscwindowms")    { viz->setOscWindowMs ((float) (double) value);       return true; }
            if (key == "oscdbrange")     { viz->setOscDbRangeGain ((float) (double) value);     return true; }

            if (key == "specresolution") { viz->setSpecResolution ((int) value);               return true; }
            if (key == "specupdatehz")   { viz->setSpecUpdateHz ((float) (double) value);       return true; }
            if (key == "specdbrange")    { viz->setSpecDbRange ((float) (double) value);        return true; }

            if (key == "vecupdatehz")    { viz->setVecUpdateHz ((float) (double) value);        return true; }
            if (key == "vecrange")       { viz->setVecRange ((float) (double) value);           return true; }
            if (key == "vecsamplecount") { viz->setVecSampleCount ((int) value);                return true; }
        }

        error = context + ": not a recognised property for this node type.";
        return false;
    }

    bool parseAndConnect (NodeGraph& graph, const juce::var& connVar, juce::String& error)
    {
        if (! connVar.isObject())
        {
            error = "Each entry in \"connections\" must be an object with \"from\" and \"to\".";
            return false;
        }

        const juce::String from = connVar.getProperty ("from", juce::var()).toString();
        const juce::String to = connVar.getProperty ("to", juce::var()).toString();

        const int fromDot = from.lastIndexOfChar ('.');
        const int toDot = to.lastIndexOfChar ('.');

        if (fromDot < 0 || toDot < 0)
        {
            error = "Connections must be written as \"nodeId.PortName\" (got \"" + from + "\" -> \"" + to + "\").";
            return false;
        }

        const juce::String srcId = from.substring (0, fromDot);
        const juce::String srcPort = from.substring (fromDot + 1);
        const juce::String dstId = to.substring (0, toDot);
        const juce::String dstPort = to.substring (toDot + 1);

        auto* srcNode = graph.findNode (srcId);
        if (srcNode == nullptr) { error = "Connection references unknown node \"" + srcId + "\"."; return false; }

        auto* dstNode = graph.findNode (dstId);
        if (dstNode == nullptr) { error = "Connection references unknown node \"" + dstId + "\"."; return false; }

        const int srcIdx = findPortIndexByName (srcNode->outputs, srcPort);
        if (srcIdx < 0) { error = "Node \"" + srcId + "\" has no output port named \"" + srcPort + "\"."; return false; }

        const int dstIdx = findInputIndexByName (*dstNode, dstPort);
        if (dstIdx < 0) { error = "Node \"" + dstId + "\" has no input port named \"" + dstPort + "\"."; return false; }

        if (! graph.connect (srcId, srcIdx, dstId, dstIdx))
        {
            const bool fromMidi = srcNode->outputs[(size_t) srcIdx]->kind.load() == SignalKind::midi;
            error = "Can't connect \"" + from + "\" to \"" + to + "\": "
                  + (fromMidi ? "a MIDI output only connects to a MIDI socket."
                              : "a MIDI socket only takes a cable from a MIDI output (a MIDI In's \"MIDI\").");
            return false;
        }
        return true;
    }

    bool parseMacros (NodeGraph& graph, const juce::var& parsed, juce::String& error)
    {
        auto* macrosArray = parsed.getProperty ("macros", juce::var()).getArray();
        if (macrosArray == nullptr)
            return true; // no "macros" key at all -- perfectly valid, most patches won't have any

        for (auto& macroVar : *macrosArray)
        {
            if (! macroVar.isObject())
            {
                error = "Each entry in \"macros\" must be an object.";
                return false;
            }

            const juce::String id = macroVar.getProperty ("id", juce::var()).toString();
            if (id.isEmpty())
            {
                error = "A macro is missing its \"id\".";
                return false;
            }

            if (graph.findMacro (id) != nullptr)
            {
                error = "Duplicate macro id \"" + id + "\".";
                return false;
            }

            auto macro = std::make_shared<Macro>();
            macro->id = id;
            macro->name = macroVar.getProperty ("name", id).toString();
            macro->colour = colourFromHexString (macroVar.getProperty ("color", juce::var()).toString(), juce::Colour (0xff4fa3e0));
            macro->value = (float) (double) macroVar.getProperty ("value", 0.0);
            macro->byHand = (float) (double) macroVar.getProperty ("byhand", macroVar.getProperty ("value", 0.0));
            graph.addMacro (macro);

            auto* targetsArray = macroVar.getProperty ("targets", juce::var()).getArray();
            if (targetsArray == nullptr)
                continue;

            for (auto& targetVar : *targetsArray)
            {
                if (! targetVar.isObject())
                {
                    error = "Macro \"" + id + "\": each entry in \"targets\" must be an object.";
                    return false;
                }

                const juce::String targetNodeId = targetVar.getProperty ("node", juce::var()).toString();
                const juce::String targetInputName = targetVar.getProperty ("input", juce::var()).toString();

                auto* targetNode = graph.findNode (targetNodeId);
                if (targetNode == nullptr)
                {
                    error = "Macro \"" + id + "\": target node \"" + targetNodeId + "\" doesn't exist.";
                    return false;
                }

                const int portIdx = findInputIndexByName (*targetNode, targetInputName);
                if (portIdx < 0)
                {
                    error = "Macro \"" + id + "\": node \"" + targetNodeId + "\" has no input named \"" + targetInputName + "\".";
                    return false;
                }

                const float rangeMin = (float) (double) targetVar.getProperty ("min", 0.0);
                const float rangeMax = (float) (double) targetVar.getProperty ("max", 1.0);

                graph.attachMacroToPort (id, targetNodeId, portIdx, rangeMin, rangeMax);
            }
        }

        return true;
    }

    bool hasLinkedRecording (const NodeGraph& graph)
    {
        return std::any_of (graph.getNodes().begin(), graph.getNodes().end(), [] (const auto& n)
        {
            if (auto* sub = dynamic_cast<const SubgraphNode*> (n.get()))
                return hasLinkedRecording (sub->getInnerGraph());
            auto* sampler = dynamic_cast<const SamplerNode*> (n.get());
            return sampler != nullptr && sampler->isLinked();
        });
    }

    juce::Array<juce::var> serializeMacros (const NodeGraph& graph, const std::function<bool (const Node&)>& only = {})
    {
        juce::Array<juce::var> macrosArray;

        for (auto& m : graph.getMacros())
        {
            juce::DynamicObject::Ptr macroObj = new juce::DynamicObject();
            macroObj->setProperty ("id", m->id);
            macroObj->setProperty ("name", m->name);
            macroObj->setProperty ("color", colourToHexString (m->colour));
            macroObj->setProperty ("value", (double) m->value.load());
            if (m->hostSlot >= 0 && std::abs (m->getValueByHand() - m->value.load()) > 1.0e-4f && hasLinkedRecording (graph))
                macroObj->setProperty ("byhand", (double) m->getValueByHand()); // see Macro::byHand

            juce::Array<juce::var> targetsArray;

            for (auto& n : graph.getNodes())
            {
                if (only != nullptr && ! only (*n))
                    continue;
                for (int i = 0; i < (int) n->inputs.size(); ++i)
                {
                    auto& in = *n->inputs[(size_t) i];
                    if (in.mode.load() != InputSourceMode::macro || isUnusedWarp (*n, in) || in.macroSource.load() != m.get())
                        continue;

                    juce::DynamicObject::Ptr targetObj = new juce::DynamicObject();
                    targetObj->setProperty ("node", n->id);
                    targetObj->setProperty ("input", in.name);
                    targetObj->setProperty ("min", (double) in.macroRangeMin.load());
                    targetObj->setProperty ("max", (double) in.macroRangeMax.load());
                    targetsArray.add (juce::var (targetObj.get()));
                }
            }

            macroObj->setProperty ("targets", targetsArray);
            macrosArray.add (juce::var (macroObj.get()));
        }

        return macrosArray;
    }

    // -- Layered ("graphviz-style") layout, used by layoutNodesInLayers()
    // below. Three stages, run in order: (1) find and set aside a small
    // set of "back" edges so what's left is guaranteed cycle-free, (2)
    // longest-path layering over that cycle-free graph to assign every
    // node a left-to-right rank, (3) a barycenter sweep to order nodes
    // *within* each rank, reducing how much cable crossing the final
    // layout has. This mirrors the well-known Sugiyama-style approach
    // graphviz's own `dot` uses for a directed graph -- not a literal
    // port of graphviz's own source, but the same general shape: rank via
    // longest path after breaking cycles, then minimise crossings within
    // each rank via barycenter/median ordering, alternating sweep
    // direction over a few passes.

    enum class DfsVisitState { unvisited, visiting, done };

    /**
        Depth-first walk from node `i` that sorts every edge reachable from
        it into `forwardSuccessors` -- every edge except a "back" edge (one
        that points at a node currently still on *this* call's own DFS
        stack, i.e. an ancestor of `i` in this walk) is kept. A back edge
        is, by construction, exactly the edge that closes a cycle -- the
        one edge in a feedback loop (see the "Feedback loops"
        section of docs/dev/NOTES_BY_CLAUDE.md) that would otherwise make "longest path from a source"
        an infinite regress. Dropping it here doesn't touch the graph
        itself or the connection it represents -- only this function's own
        local view of which edges longest-path ranking is allowed to
        follow; every original connection is still drawn once nodes are
        back on the canvas, this only ever affects layout.
    */
    void classifyForwardEdges (int i, const std::vector<std::vector<int>>& successors,
                                std::vector<DfsVisitState>& state, std::vector<std::vector<int>>& forwardSuccessors)
    {
        state[(size_t) i] = DfsVisitState::visiting;

        for (int j : successors[(size_t) i])
        {
            if (state[(size_t) j] == DfsVisitState::visiting)
                continue; // back edge -- closes a cycle to an ancestor still on this walk's own stack; drop it

            forwardSuccessors[(size_t) i].push_back (j);

            if (state[(size_t) j] == DfsVisitState::unvisited)
                classifyForwardEdges (j, successors, state, forwardSuccessors);
        }

        state[(size_t) i] = DfsVisitState::done;
    }

    struct LayeredLayout
    {
        // layerOrder[r] is every node index at rank r, left to right
        // meaning top to bottom within that column -- already ordered by
        // the barycenter sweep, ready to place directly.
        std::vector<std::vector<int>> layerOrder;
    };

    LayeredLayout computeLayeredLayout (const std::vector<std::shared_ptr<Node>>& nodes)
    {
        const int n = (int) nodes.size();

        std::unordered_map<Node*, int> indexOf;
        indexOf.reserve ((size_t) n);
        for (int i = 0; i < n; ++i)
            indexOf[nodes[(size_t) i].get()] = i;

        // Full adjacency, both directions, deduplicated per node pair (two
        // ports both fed from the same source node shouldn't count as two
        // separate edges for either ranking or ordering purposes) -- built
        // once here and used for two different things below: the acyclic
        // "forward" subset of this feeds ranking, but ordering afterward
        // deliberately uses this *full*, original adjacency, back edges
        // included, since minimising crossings has no need for
        // acyclicity, and dropping a real cable from the ordering pass
        // would just make that cable more likely to cross others than it
        // needs to.
        std::vector<std::vector<int>> successors ((size_t) n), predecessors ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            for (auto& in : nodes[(size_t) i]->inputs)
            {
                if (in->mode.load() != InputSourceMode::connection)
                    continue;

                auto* src = in->sourceNode.load();
                if (src == nullptr)
                    continue;

                const auto it = indexOf.find (src);
                if (it == indexOf.end())
                    continue; // shouldn't happen -- every sourceNode belongs to this same graph -- but resolve() itself never trusts this pointer unchecked either, so neither does this

                const int srcIdx = it->second;
                auto& srcSuccessors = successors[(size_t) srcIdx];
                if (std::find (srcSuccessors.begin(), srcSuccessors.end(), i) == srcSuccessors.end())
                {
                    srcSuccessors.push_back (i);
                    predecessors[(size_t) i].push_back (srcIdx);
                }
            }
        }

        // --- Stage 1 + 2: break cycles, then rank via longest path.
        std::vector<DfsVisitState> state ((size_t) n, DfsVisitState::unvisited);
        std::vector<std::vector<int>> forwardSuccessors ((size_t) n);
        for (int i = 0; i < n; ++i)
            if (state[(size_t) i] == DfsVisitState::unvisited)
                classifyForwardEdges (i, successors, state, forwardSuccessors);

        // forwardSuccessors is now guaranteed acyclic, so Kahn's algorithm
        // over it finishes every node's rank in one pass: a node is only
        // ever dequeued -- and only ever used to update its own
        // successors' rank -- once every one of *its* forward
        // predecessors has already finalised theirs, which is exactly
        // what "wait until in-degree reaches zero" guarantees.
        std::vector<int> inDegree ((size_t) n, 0);
        for (int i = 0; i < n; ++i)
            for (int j : forwardSuccessors[(size_t) i])
                ++inDegree[(size_t) j];

        std::vector<int> rank ((size_t) n, 0);
        std::vector<int> ready;
        for (int i = 0; i < n; ++i)
            if (inDegree[(size_t) i] == 0)
                ready.push_back (i);

        for (size_t qi = 0; qi < ready.size(); ++qi)
        {
            const int i = ready[qi];
            for (int j : forwardSuccessors[(size_t) i])
            {
                rank[(size_t) j] = juce::jmax (rank[(size_t) j], rank[(size_t) i] + 1);
                if (--inDegree[(size_t) j] == 0)
                    ready.push_back (j);
            }
        }

        const int maxRank = rank.empty() ? 0 : *std::max_element (rank.begin(), rank.end());

        // --- Stage 3: order within each rank via a barycenter sweep.
        LayeredLayout layout;
        layout.layerOrder.resize ((size_t) maxRank + 1);
        for (int i = 0; i < n; ++i)
            layout.layerOrder[(size_t) rank[(size_t) i]].push_back (i);

        std::vector<int> positionInLayer ((size_t) n, 0);
        const auto refreshPositions = [&]
        {
            for (auto& layer : layout.layerOrder)
                for (int p = 0; p < (int) layer.size(); ++p)
                    positionInLayer[(size_t) layer[(size_t) p]] = p;
        };
        refreshPositions();

        // A handful of passes, alternating both which neighbouring rank
        // each one anchors against *and* the direction ranks are swept in
        // to match -- anchoring against predecessors (the rank to the
        // left) while sweeping left-to-right means each rank sees its
        // anchor's just-updated position from *this same* pass, not a
        // stale one from the last; anchoring against successors needs the
        // sweep reversed for the same reason to hold in that direction.
        // This is the standard Sugiyama-layout down-sweep/up-sweep pairing,
        // and the standard compromise between quality and cost: one pass
        // only ever lets a rank react to whichever neighbour it's
        // currently sweeping against, so alternating both together is
        // what gives a change on one side of the graph a chance to ripple
        // all the way across before this settles.
        constexpr int orderingIterations = 4;
        for (int iter = 0; iter < orderingIterations; ++iter)
        {
            const bool useSuccessors = (iter % 2) != 0;

            for (int step = 0; step <= maxRank; ++step)
            {
                // Sweeping right-to-left (successors) or left-to-right
                // (predecessors) -- see this loop's own comment above.
                const int r = useSuccessors ? (maxRank - step) : step;
                auto& layer = layout.layerOrder[(size_t) r];

                std::vector<std::pair<double, int>> keyed;
                keyed.reserve (layer.size());

                for (int nodeIdx : layer)
                {
                    const auto& neighbours = useSuccessors ? successors[(size_t) nodeIdx] : predecessors[(size_t) nodeIdx];

                    if (neighbours.empty())
                    {
                        // No anchor on this side -- hold its current
                        // position rather than collapsing every
                        // unanchored node to the same sort key (which
                        // would otherwise clump them all at one edge of
                        // the layer regardless of where they'd drifted to
                        // on some earlier pass).
                        keyed.push_back ({ (double) positionInLayer[(size_t) nodeIdx], nodeIdx });
                        continue;
                    }

                    double sum = 0.0;
                    for (int nb : neighbours)
                        sum += (double) positionInLayer[(size_t) nb];
                    keyed.push_back ({ sum / (double) neighbours.size(), nodeIdx });
                }

                std::stable_sort (keyed.begin(), keyed.end(),
                                   [] (const auto& a, const auto& b) { return a.first < b.first; });

                for (int p = 0; p < (int) keyed.size(); ++p)
                    layer[(size_t) p] = keyed[(size_t) p].second;

                // Refreshed after every rank, not just once per full
                // sweep, so a later rank in *this same* pass already sees
                // an earlier rank's just-updated positions rather than
                // its stale pre-sweep ones.
                refreshPositions();
            }
        }

        return layout;
    }
} // namespace

void layoutNodesInLayers (NodeGraph& graph)
{
    constexpr float columnGap = 70.0f, rowGap = 30.0f;

    auto& nodes = graph.getNodes();
    if (nodes.empty())
        return;

    const auto layout = computeLayeredLayout (nodes);
    const int maxRank = (int) layout.layerOrder.size() - 1;

    // Each layer is a column as wide as its widest node, centred.
    float x = 0.0f;
    for (int r = 0; r <= maxRank; ++r)
    {
        auto& layer = layout.layerOrder[(size_t) r];

        float width = 0.0f, height = -rowGap;
        for (int nodeIdx : layer)
        {
            const auto size = roughBounds (*nodes[(size_t) nodeIdx]);
            width = juce::jmax (width, size.getWidth());
            height += size.getHeight() + rowGap;
        }

        float y = canvasWorldCenter - height * 0.5f;
        for (int nodeIdx : layer)
        {
            auto& n = *nodes[(size_t) nodeIdx];
            n.editorPosition = { x, y };
            y += roughBounds (n).getHeight() + rowGap;
        }
        x += width + columnGap;
    }

    for (auto& n : nodes)
        n->editorPosition.x += canvasWorldCenter - (x - columnGap) * 0.5f;
}

ParsedGraphResult parseGraphFromText (const juce::String& text, const GraphParseContext& context)
{
    juce::var parsed;
    const auto jsonResult = juce::JSON::parse (text, parsed);

    if (! jsonResult.wasOk())
    {
        ParsedGraphResult result;
        const auto what = jsonResult.getErrorMessage(); // "line:column: error: what's wrong"
        result.error = "Line " + what.upToFirstOccurrenceOf (":", false, false) + ": " + what.fromFirstOccurrenceOf ("error: ", false, false);
        return result;
    }

    useNewSocketNames (parsed);
    return parseGraphFromVar (parsed, context, true);
}

void useNewSocketNames (const juce::var& graph, int fileVersion)
{
    const auto* nodes = graph.getProperty ("nodes", juce::var()).getArray();
    if (nodes == nullptr)
        return;

    const int version = (int) graph.getProperty ("version", fileVersion);
    if (version >= newSocketNamesVersion)
        return;
    if (version <= 0 && ! std::all_of (nodes->begin(), nodes->end(), [] (const juce::var& n) { return n.hasProperty ("x") && n.hasProperty ("y"); }))
        return; // written by hand

    juce::StringArray oscillators;
    for (const auto& node : *nodes)
        if (node.getProperty ("type", juce::var()).toString().equalsIgnoreCase ("Oscillator"))
            oscillators.add (node.getProperty ("id", juce::var()).toString());

    const auto rename = [&oscillators] (const juce::var& item, const juce::String& nodeId, const juce::String& input, const char* key, const juce::String& newValue)
    {
        if (auto* object = item.getDynamicObject(); object != nullptr && input.equalsIgnoreCase ("Phase") && oscillators.contains (nodeId))
            object->setProperty (key, newValue);
    };
    const auto renameTargets = [&rename] (const juce::var& list)
    {
        if (const auto* targets = list.getArray())
            for (const auto& t : *targets)
                rename (t, t.getProperty ("node", juce::var()).toString(), t.getProperty ("input", juce::var()).toString(), "input", "Start Phase");
    };

    if (const auto* cables = graph.getProperty ("connections", juce::var()).getArray())
        for (const auto& cable : *cables)
        {
            const auto to = cable.getProperty ("to", juce::var()).toString();
            const auto nodeId = to.upToLastOccurrenceOf (".", false, false);
            rename (cable, nodeId, to.fromLastOccurrenceOf (".", false, false), "to", nodeId + ".Start Phase");
        }
    if (const auto* macros = graph.getProperty ("macros", juce::var()).getArray())
        for (const auto& macro : *macros)
            renameTargets (macro.getProperty ("targets", juce::var()));
    renameTargets (graph.getProperty ("macrolinks", juce::var())); // copied nodes' (see NodeGraphCanvas::getSelectionAsText())
}

std::shared_ptr<SubgraphNode> instantiateSubgraph (const juce::String& nodeId, const juce::String& definitionId,
                                                   const GraphParseContext& context, juce::String& error)
{
    if (context.library == nullptr)
    {
        error = "Node \"" + nodeId + "\" is a Subgraph, which needs the project its graph lives in. Load the whole project file instead.";
        return nullptr;
    }

    const auto* def = context.library->find (definitionId);
    if (def == nullptr)
    {
        error = "Subgraph node \"" + nodeId + "\" uses graph \"" + definitionId + "\", which isn't in this project.";
        return nullptr;
    }

    juce::StringArray localStack;
    auto* stack = context.instantiating != nullptr ? context.instantiating : &localStack;

    if (stack->contains (definitionId))
    {
        error = "Graph \"" + def->name + "\" contains itself (through " + stack->joinIntoString (" > ") + " > " + definitionId + ").";
        return nullptr;
    }

    GraphParseContext inner;
    inner.library = context.library;
    inner.instantiating = stack;

    stack->add (definitionId);
    auto parsed = parseGraphStateVar (def->content, inner);
    stack->removeString (definitionId);

    if (! parsed.success)
    {
        error = "In graph \"" + def->name + "\": " + parsed.error;
        return nullptr;
    }

    // A subgraph's macros are driven by its node's knobs/inputs, never by
    // a host automation slot -- even if the definition came from a file
    // that was once a top-level patch with slots of its own.
    for (auto& m : parsed.graph->getMacros())
        m->hostSlot = -1;

    auto node = std::make_shared<SubgraphNode> (nodeId, definitionId, std::shared_ptr<NodeGraph> (parsed.graph.release()));
    node->baselineSignature = computeGraphSignature (node->getInnerGraph());
    return node;
}

ParsedGraphResult parseGraphFromVar (const juce::var& parsed, const GraphParseContext& context, bool applyLayout)
{
    ParsedGraphResult result;

    if (! parsed.isObject())
    {
        result.error = "Expected a JSON object with \"nodes\" and \"connections\" at the top level.";
        return result;
    }

    auto graph = std::make_unique<NodeGraph>();

    if (auto* nodesArray = parsed.getProperty ("nodes", juce::var()).getArray())
    {
        for (auto& nodeVar : *nodesArray)
        {
            if (! nodeVar.isObject())
            {
                result.error = "Each entry in \"nodes\" must be an object.";
                return result;
            }

            const juce::String id = nodeVar.getProperty ("id", juce::var()).toString();
            const juce::String typeStr = nodeVar.getProperty ("type", juce::var()).toString();

            if (id.isEmpty())
            {
                result.error = "A node is missing its \"id\".";
                return result;
            }

            if (graph->findNode (id) != nullptr)
            {
                result.error = "Duplicate node id \"" + id + "\".";
                return result;
            }

            const auto nodeType = nodeTypeFromIdentifier (typeStr);
            if (! nodeType.has_value())
            {
                result.error = "Node \"" + id + "\": unknown type \"" + typeStr + "\".";
                return result;
            }

            auto propsVar = nodeVar.getProperty ("properties", juce::var());

            std::shared_ptr<Node> node;

            if (*nodeType == NodeType::subgraph)
            {
                // Its sockets come from the graph it uses, so that has to
                // be known -- and built -- before any other property (a
                // socket value) or connection can be applied to it.
                const auto graphId = propsVar.getProperty ("graph", juce::var()).toString();
                if (graphId.isEmpty())
                {
                    result.error = "Subgraph node \"" + id + "\" is missing its \"graph\" property (which graph it uses).";
                    return result;
                }

                auto subgraph = instantiateSubgraph (id, graphId, context, result.error);
                if (subgraph == nullptr)
                    return result;
                subgraph->restrike = false; // unless the text says otherwise: see NodeGraph::VoiceBox
                node = subgraph;
            }
            else
            {
                node = createNode (*nodeType, id);
            }

            if (node == nullptr)
            {
                result.error = "Node \"" + id + "\": failed to create.";
                return result;
            }

            if (! applyNodeProperties (*node, propsVar, result.error))
                return result;

            graph->addNode (std::move (node));
        }
    }

    int audioOutCount = 0;
    for (auto& n : graph->getNodes())
        if (dynamic_cast<AudioOutputNode*> (n.get()) != nullptr)
            ++audioOutCount;

    if (audioOutCount > 1)
    {
        result.error = "A patch can only have one Audio Out node (found " + juce::String (audioOutCount) + ").";
        return result;
    }

    if (auto* connsArray = parsed.getProperty ("connections", juce::var()).getArray())
    {
        for (auto& connVar : *connsArray)
        {
            if (! parseAndConnect (*graph, connVar, result.error))
                return result;
        }
    }

    graph->latency = juce::jlimit (0.0, maxLatency, (double) parsed.getProperty ("latency", 0.0));

    // Voice boxes.
    if (auto* boxes = parsed.getProperty ("voiceboxes", juce::var()).getArray())
    {
        for (auto& b : *boxes)
        {
            NodeGraph::VoiceBox box;
            box.id = b.getProperty ("id", "voicebox-" + juce::String (graph->voiceBoxes.size() + 1)).toString();
            box.bounds = { (float) (double) b.getProperty ("x", 0.0), (float) (double) b.getProperty ("y", 0.0),
                           (float) (double) b.getProperty ("w", 600.0), (float) (double) b.getProperty ("h", 400.0) };
            box.voices = juce::jlimit (1, 64, (int) b.getProperty ("voices", 8));
            box.restrike = (bool) b.getProperty ("restrike", false);
            graph->voiceBoxes.push_back (box);
        }
    }

    if (! parseMacros (*graph, parsed, result.error))
        return result;

    result.addedMidiInId = upgradeLegacyMidi (*graph);

    if (applyLayout)
    {
        layoutNodesInLayers (*graph);
        fitVoiceBoxes (*graph, parsed);
    }
    if (result.addedMidiInId.isNotEmpty())
        placeMidiInBesideListeners (*graph, result.addedMidiInId);

    result.success = true;
    result.graph = std::move (graph);
    return result;
}

juce::var serializeNodeProperties (const Node& nodeRef)
{
    // Settings only ever read here; const_cast because a few getters aren't const.
    Node* n = const_cast<Node*> (&nodeRef);
    juce::DynamicObject::Ptr propsObj = new juce::DynamicObject();
    bool hasProps = false;

    for (auto& in : n->inputs)
    {
        if (in->acceptsMidi || in->recorded)
            continue; // a MIDI socket only ever has a connection, written with the connections below, and so does a recording's

        const auto key = normaliseKey (in->name);

        switch (in->mode.load())
        {
            case InputSourceMode::constant:
                // An Oscillator's Phase has no number. Its Start Phase is left out at 0, so 0.1.3 can still open the patch.
                // What only a wavetable uses is left out until there is one.
                if (auto* osc = dynamic_cast<OscillatorNode*> (n); osc != nullptr
                        && (in.get() == &osc->phaseInput
                            || (in.get() == &osc->startPhaseInput && juce::exactlyEqual (in->constantValue.load(), 0.0f))
                            || ((in.get() == &osc->tablePositionInput || in.get() == &osc->tableBlendInput) && ! osc->hasTable())
                            || isUnusedUnisonInput (*osc, *in) || isUnusedWarp (*osc, *in)))
                    break;
                propsObj->setProperty (key, (double) in->constantValue.load());
                hasProps = true;
                break;
            case InputSourceMode::midi:
                propsObj->setProperty (key, midiSourceToText (in->midiType.load(), in->midiControllerNumber.load()));
                hasProps = true;
                break;
            case InputSourceMode::connection:
                break; // represented in "connections", not properties
            case InputSourceMode::macro:
                break; // represented in "macros"[].targets, not properties -- see serializeMacros()
        }
    }

    // ConstantNode's "value" is written by the generic port loop just
    // above (its InputPort is named "Value", same as every other
    // node's own named inputs) -- see the matching comment on the
    // parse side for why there's no special case for it here anymore.
    if (auto* osc = dynamic_cast<OscillatorNode*> (n))
    {
        const char* w = "sine";
        switch (osc->getWaveform())
        {
            case OscillatorNode::Waveform::sine:     w = "sine";     break;
            case OscillatorNode::Waveform::saw:      w = "saw";      break;
            case OscillatorNode::Waveform::square:   w = "square";   break;
            case OscillatorNode::Waveform::triangle: w = "triangle"; break;
            case OscillatorNode::Waveform::custom:   w = "custom";   break;
            case OscillatorNode::Waveform::wavetable: w = "wavetable"; break;
        }
        propsObj->setProperty ("waveform", juce::String (w));
        if (osc->hasCustomWave())
        {
            juce::Array<juce::var> points;
            for (float v : osc->getCustomWave())
                points.add (std::round ((double) v * 1000.0) / 1000.0);
            propsObj->setProperty ("wave", points);
        }
        if (osc->getTableName().isNotEmpty())
            propsObj->setProperty (osc->isTableInPack() ? "packtable" : "table", osc->getTableName());
        else if (osc->getTableWaves().isArray())
            propsObj->setProperty ("table", osc->getTableWaves());
        propsObj->setProperty ("freqmode", osc->getFrequencyMode() == OscillatorNode::FrequencyMode::bpm ? "bpm" : "hz");
        if (osc->getFrequencyMode() == OscillatorNode::FrequencyMode::bpm && osc->isNoteLengthChosen())
            propsObj->setProperty ("notelength", osc->getAnchoredLength());
        propsObj->setProperty ("syncstraight", osc->getSyncStraight());
        propsObj->setProperty ("synctriplet", osc->getSyncTriplet());
        propsObj->setProperty ("syncdotted", osc->getSyncDotted());
        propsObj->setProperty ("followlivetempo", osc->getFollowLiveTempo());
        if (osc->isFullRange())
            propsObj->setProperty ("fullrange", true);
        propsObj->setProperty ("poly", osc->getPolyMode());
        if (osc->getPolyVoices() != OscillatorNode::defaultPolyVoices)
            propsObj->setProperty ("voices", osc->getPolyVoices());
        if (osc->getUnison() > 1)
            propsObj->setProperty ("unison", osc->getUnison());
        if (osc->getSpacing() != Unison::Spacing::smooth)
            propsObj->setProperty ("spacing", spacingNames[(size_t) osc->getSpacing()]);
        if (osc->getStack() != Unison::Stack::none)
            propsObj->setProperty ("stack", stackNames[(size_t) osc->getStack()]);
        if (const auto shown = osc->shownSockets.load(); shown != 0)
        {
            juce::Array<juce::var> names;
            for (size_t k = 0; k < unisonInputsOf (*osc).size(); ++k)
                if (((shown >> k) & 1u) != 0)
                    names.add (normaliseKey (unisonInputsOf (*osc)[k]->name));
            propsObj->setProperty ("sockets", names);
        }
        if (const int count = osc->getNumWarps(); count > 0)
        {
            juce::Array<juce::var> warps;
            for (int i = 0; i < count; ++i)
                warps.add (warpNames[(size_t) osc->getWarps()[(size_t) i]]);
            propsObj->setProperty ("warps", warps);
        }
        hasProps = true;
    }
    else if (auto* delayNode = dynamic_cast<DelayNode*> (n))
    {
        const char* m = "ms";
        switch (delayNode->getTimeMode())
        {
            case DelayNode::TimeMode::milliseconds: m = "ms";      break;
            case DelayNode::TimeMode::bpm:           m = "bpm";     break;
            case DelayNode::TimeMode::samples:       m = "samples"; break;
        }
        propsObj->setProperty ("timemode", juce::String (m));
        if (delayNode->getTimeMode() == DelayNode::TimeMode::bpm && delayNode->isNoteLengthChosen())
            propsObj->setProperty ("notelength", delayNode->getAnchoredLength());
        propsObj->setProperty ("syncstraight", delayNode->getSyncStraight());
        propsObj->setProperty ("synctriplet", delayNode->getSyncTriplet());
        propsObj->setProperty ("syncdotted", delayNode->getSyncDotted());
        propsObj->setProperty ("followlivetempo", delayNode->getFollowLiveTempo());
        hasProps = true;
    }
    else if (auto* randomNode = dynamic_cast<RandomNode*> (n))
    {
        const char* m = "samples";
        switch (randomNode->getTimeMode())
        {
            case RandomNode::TimeMode::samples:      m = "samples"; break;
            case RandomNode::TimeMode::milliseconds: m = "ms";      break;
            case RandomNode::TimeMode::hz:           m = "hz";      break;
            case RandomNode::TimeMode::bpm:          m = "bpm";     break;
        }
        const char* g = "linear";
        switch (randomNode->getGlideShape())
        {
            case RandomNode::GlideShape::linear:    g = "linear";    break;
            case RandomNode::GlideShape::easeIn:    g = "easein";    break;
            case RandomNode::GlideShape::easeOut:   g = "easeout";   break;
            case RandomNode::GlideShape::easeInOut: g = "easeinout"; break;
        }
        propsObj->setProperty ("timemode", juce::String (m));
        propsObj->setProperty ("glide", juce::String (g));
        if (randomNode->getTimeMode() == RandomNode::TimeMode::bpm)
            propsObj->setProperty ("notelength", randomNode->getAnchoredLength());
        propsObj->setProperty ("syncstraight", randomNode->getSyncStraight());
        propsObj->setProperty ("synctriplet", randomNode->getSyncTriplet());
        propsObj->setProperty ("syncdotted", randomNode->getSyncDotted());
        hasProps = true;
    }
    else if (auto* math = dynamic_cast<MathNode*> (n))
    {
        const char* op = "add";
        switch (math->getOperation())
        {
            case MathNode::Operation::add:      op = "add";      break;
            case MathNode::Operation::subtract: op = "subtract"; break;
            case MathNode::Operation::multiply: op = "multiply"; break;
            case MathNode::Operation::divide:   op = "divide";   break;
            case MathNode::Operation::modulo:   op = "modulo";   break;
            case MathNode::Operation::power:    op = "power";    break;
        }
        propsObj->setProperty ("operation", juce::String (op));
        hasProps = true;
    }
    else if (auto* filter = dynamic_cast<FilterNode*> (n))
    {
        const char* t = "lowpass";
        switch (filter->getType())
        {
            case FilterNode::Type::lowPass:  t = "lowpass";  break;
            case FilterNode::Type::highPass: t = "highpass"; break;
            case FilterNode::Type::bandPass: t = "bandpass"; break;
        }
        propsObj->setProperty ("filtertype", juce::String (t));

        int slopeDb = 12;
        switch (filter->getSlope())
        {
            case FilterNode::Slope::db6:  slopeDb = 6;  break;
            case FilterNode::Slope::db12: slopeDb = 12; break;
            case FilterNode::Slope::db18: slopeDb = 18; break;
            case FilterNode::Slope::db24: slopeDb = 24; break;
        }
        propsObj->setProperty ("slope", slopeDb);

        hasProps = true;
    }
    else if (auto* shaper = dynamic_cast<ShaperNode*> (n))
    {
        propsObj->setProperty ("curve", juce::String (shaperCurveNames[(int) shaper->getCurve()]));
        hasProps = true;
    }
    else if (auto* midiIn = dynamic_cast<MidiInNode*> (n))
    {
        propsObj->setProperty ("channel", midiIn->channel.load());
        propsObj->setProperty ("low", midiIn->lowNote.load());
        propsObj->setProperty ("high", midiIn->highNote.load());
        propsObj->setProperty ("transpose", midiIn->transpose.load());
        propsObj->setProperty ("cc", midiIn->ccNumber.load());
        propsObj->setProperty ("values", midiIn->showValues);
        hasProps = true;
    }
    else if (auto* arp = dynamic_cast<ArpeggiatorNode*> (n))
    {
        if (arp->rateInput.mode.load() == InputSourceMode::constant)
        {
            // By name, as long as that says exactly the same.
            const double length = ArpeggiatorNode::lengthForRate (arp->rateInput.constantValue.load());
            const auto name = TempoSync::nameOfLength (length);
            if (std::abs (TempoSync::lengthFromText (name) / length - 1.0) < 1.0e-5)
                propsObj->setProperty ("rate", name);
        }
        propsObj->setProperty ("shape", ArpeggiatorNode::shapeToText (arp->getShape()));
        if (arp->hasPattern() || arp->getShape() == ArpeggiatorNode::Shape::pattern)
            propsObj->setProperty ("pattern", arp->patternToText());
        propsObj->setProperty ("steps", arp->getSteps());
        propsObj->setProperty ("velocities", arp->velocitiesToText());
        propsObj->setProperty ("restart", arp->restartOnChord.load());
        propsObj->setProperty ("syncstraight", arp->syncStraight.load());
        propsObj->setProperty ("synctriplet", arp->syncTriplet.load());
        propsObj->setProperty ("syncdotted", arp->syncDotted.load());
        propsObj->setProperty ("values", arp->showValues);
        hasProps = true;
    }
    else if (auto* listener = dynamic_cast<AudioToMidiNode*> (n))
    {
        propsObj->setProperty ("measure", listener->measure.load() == AudioToMidiNode::Measure::level ? "db" : "value");
        propsObj->setProperty ("followpitch", listener->followPitch.load());
        propsObj->setProperty ("key", AudioToMidiNode::keyName (listener->key.load()));
        propsObj->setProperty ("scale", AudioToMidiNode::scaleToText (listener->scale.load()));
        propsObj->setProperty ("values", listener->showValues);
        hasProps = true;
    }
    else if (auto* env = dynamic_cast<EnvelopeNode*> (n))
    {
        if (! env->restartOnEachNote.load())
        {
            propsObj->setProperty ("restart", false);
            hasProps = true;
        }
        // Curves: only when changed from the default, rounded so the text stays tidy.
        const auto curve = [&] (const char* key, float v, float def)
        {
            if (std::abs (v - def) > 1.0e-4f)
            {
                propsObj->setProperty (key, std::round ((double) v * 1000.0) / 1000.0);
                hasProps = true;
            }
        };
        curve ("attackcurve", env->attackCurve.load(), EnvelopeNode::defaultAttackCurve);
        curve ("decaycurve", env->decayCurve.load(), EnvelopeNode::defaultDecayCurve);
        curve ("releasecurve", env->releaseCurve.load(), EnvelopeNode::defaultReleaseCurve);
    }
    else if (auto* range = dynamic_cast<RangeNode*> (n))
    {
        propsObj->setProperty ("log", range->getLogMode());
        if (range->isFromZero())
            propsObj->setProperty ("zerotoone", true);
        hasProps = true;
    }
    else if (auto* note = dynamic_cast<CommentNode*> (n))
    {
        propsObj->setProperty ("text", note->text);
        hasProps = true;
    }
    else if (auto* sampler = dynamic_cast<SamplerNode*> (n))
    {
        propsObj->setProperty ("loop", sampler->loop.load());
        propsObj->setProperty ("playonload", sampler->playOnLoad.load());
        propsObj->setProperty ("gate", sampler->playOnlyWhileMidiHeld.load());
        propsObj->setProperty ("poly", sampler->polyMode.load());
        if (sampler->getPolyVoices() != SamplerNode::defaultPolyVoices)
            propsObj->setProperty ("voices", sampler->getPolyVoices());
        propsObj->setProperty ("retrigger", sampler->retriggerOnMidi.load());

        // A file goes by its name (see Sounds.h), and one that came with a
        // pack by where it is in the packs folder, so it's found wherever
        // the pack is installed.
        if (sampler->getSoundName().isNotEmpty())
            propsObj->setProperty (sampler->isSoundInPack() ? "packsample" : "file", sampler->getSoundName());
        else if (sampler->getBuiltInName().isNotEmpty())
            propsObj->setProperty ("sample", sampler->getBuiltInName()); // a built-in sample: its name, not the audio
        else if (sampler->getRecordingId().isNotEmpty() && ! sampler->isLinked())
            propsObj->setProperty ("recording", sampler->getRecordingId()); // see Recordings.h

        // New in 0.1.4: left out unless they matter, so 0.1.3 can open a patch that doesn't use them.
        if (const int root = sampler->rootNote.load(); root != SamplerNode::midiRootNote)
            propsObj->setProperty ("root", root);
        if (sampler->isLinked())
        {
            propsObj->setProperty ("beats", sampler->recordBeats);
            if (sampler->recordTake != 0)
                propsObj->setProperty ("take", sampler->recordTake);
        }

        hasProps = true;
    }
    else if (auto* viz = dynamic_cast<VisualizerNode*> (n))
    {
        const char* m = "oscilloscope";
        switch (viz->getDisplayMode())
        {
            case VisualizerNode::DisplayMode::oscilloscope: m = "oscilloscope"; break;
            case VisualizerNode::DisplayMode::spectrum:     m = "spectrum";     break;
            case VisualizerNode::DisplayMode::vectorscope:  m = "vectorscope";  break;
        }
        propsObj->setProperty ("displaymode", juce::String (m));

        propsObj->setProperty ("oscupdatehz", (double) viz->getOscUpdateHz());
        propsObj->setProperty ("oscwindowms", (double) viz->getOscWindowMs());
        propsObj->setProperty ("oscdbrange", (double) viz->getOscDbRangeGain());

        propsObj->setProperty ("specresolution", viz->getSpecResolution());
        propsObj->setProperty ("specupdatehz", (double) viz->getSpecUpdateHz());
        propsObj->setProperty ("specdbrange", (double) viz->getSpecDbRange());

        propsObj->setProperty ("vecupdatehz", (double) viz->getVecUpdateHz());
        propsObj->setProperty ("vecrange", (double) viz->getVecRange());
        propsObj->setProperty ("vecsamplecount", viz->getVecSampleCount());

        hasProps = true;
    }

    else if (auto* gin = dynamic_cast<GraphInputNode*> (n))
    {
        propsObj->setProperty ("name", gin->portName);
        propsObj->setProperty ("default", (double) gin->defaultValue.load());
        propsObj->setProperty ("order", gin->order);
        if (gin->isMidi())
            propsObj->setProperty ("midi", true);
        hasProps = true;
    }
    else if (auto* gout = dynamic_cast<GraphOutputNode*> (n))
    {
        propsObj->setProperty ("name", gout->portName);
        propsObj->setProperty ("order", gout->order);
        hasProps = true;
    }
    else if (auto* sub = dynamic_cast<SubgraphNode*> (n))
    {
        propsObj->setProperty ("graph", sub->getDefinitionId());
        if (sub->perNote.load())
        {
            propsObj->setProperty ("pernote", true);
            propsObj->setProperty ("voices", sub->voices.load());
            if (sub->restrike.load())
                propsObj->setProperty ("restrike", true);
        }
        if (sub->off.load())
            propsObj->setProperty ("bypass", true); // what it's been called since version 3
        hasProps = true;
    }

    if (n->off.load() && dynamic_cast<SubgraphNode*> (n) == nullptr)
    {
        propsObj->setProperty ("off", true);
        hasProps = true;
    }

    return hasProps ? juce::var (propsObj.get()) : juce::var();
}

juce::var withThoseBackToNormal (const juce::var& now, const juce::var& before)
{
    // Every setting that serializeNodeProperties() only writes when it matters,
    // but for what a per-note copy is given another way (its inputs' numbers, its sound).
    static const std::map<juce::String, juce::var> normal {
        { "unison", 1 }, { "spacing", spacingNames[0] }, { "stack", stackNames[0] }, { "fullrange", false },
        { "restart", true }, { "attackcurve", EnvelopeNode::defaultAttackCurve }, { "decaycurve", EnvelopeNode::defaultDecayCurve },
        { "releasecurve", EnvelopeNode::defaultReleaseCurve }, { "zerotoone", false }, { "root", SamplerNode::midiRootNote }, { "off", false }, { "bypass", false },
        { "sockets", juce::Array<juce::var>() }, { "warps", juce::Array<juce::var>() }, { "warp1", {} }, { "warp2", {} }, { "warp3", {} }, { "warp4", {} },
    };

    juce::DynamicObject::Ptr all = now.getDynamicObject() != nullptr ? new juce::DynamicObject (*now.getDynamicObject()) : new juce::DynamicObject();
    if (const auto* was = before.getDynamicObject())
        for (const auto& p : was->getProperties())
            if (const auto it = normal.find (p.name.toString()); it != normal.end() && ! now.hasProperty (p.name))
                all->setProperty (p.name, it->second);
    return juce::var (all.get());
}

bool applyNodeProperties (Node& node, const juce::var& props, juce::String& error, const juce::StringArray& skipKeys)
{
    if (props.hasProperty ("warps") && ! applyNodeProperty (node, "warps", props["warps"], error)) // how much of each comes after what they are
        return false;
    if (auto* obj = props.getDynamicObject())
        for (auto& p : obj->getProperties())
            if (! skipKeys.contains (p.name.toString()) && p.name.toString() != "warps")
                if (! applyNodeProperty (node, p.name.toString(), p.value, error))
                    return false;
    return true;
}

const juce::StringArray& sharedProperties()
{
    static const juce::StringArray keys { "file", "packsample", "sample", "recording", "table", "packtable" };
    return keys;
}

std::shared_ptr<Node> cloneNodeForVoice (const Node& master)
{
    const auto type = identifyNodeType (master);
    if (type == NodeType::subgraph)
        return nullptr;

    auto clone = createNode (type, master.id);
    if (clone == nullptr)
        return nullptr;
    if (auto* o = dynamic_cast<OscillatorNode*> (clone.get()))
        if (const auto* from = dynamic_cast<const OscillatorNode*> (&master))
            o->varyFrom (*from);

    juce::String ignored;
    applyNodeProperties (*clone, serializeNodeProperties (master), ignored, sharedProperties());

    // One decoded sample or wavetable, not one per voice.
    if (auto* s = dynamic_cast<SamplerNode*> (clone.get()))
        if (const auto* from = dynamic_cast<const SamplerNode*> (&master))
            s->shareSampleFrom (*from);
    if (auto* o = dynamic_cast<OscillatorNode*> (clone.get()))
        if (const auto* from = dynamic_cast<const OscillatorNode*> (&master))
            o->shareTableFrom (*from);
    if (auto* r = dynamic_cast<RandomNode*> (clone.get()))
        if (const auto* from = dynamic_cast<const RandomNode*> (&master))
            r->useSeedFrom (*from);

    return clone;
}

namespace
{
    juce::var serializeNodes (const NodeGraph& graph, const std::function<bool (const Node&)>& only)
    {
        juce::DynamicObject::Ptr root = new juce::DynamicObject();
        juce::Array<juce::var> nodesArray;
        juce::Array<juce::var> connsArray;

        for (auto& n : graph.getNodes())
        {
            if (only != nullptr && ! only (*n))
                continue;

            juce::DynamicObject::Ptr nodeObj = new juce::DynamicObject();
            nodeObj->setProperty ("id", n->id);
            nodeObj->setProperty ("type", nodeTypeToIdentifier (identifyNodeType (*n)));

            const auto props = serializeNodeProperties (*n);
            if (props.isObject())
                nodeObj->setProperty ("properties", props);

            nodesArray.add (juce::var (nodeObj.get()));

            for (auto& in : n->inputs)
            {
                if (in->mode.load() != InputSourceMode::connection)
                    continue;

                auto* src = in->sourceNode.load();
                if (src == nullptr || isUnusedWarp (*n, *in) || (only != nullptr && (in->recorded || ! only (*src))))
                    continue;

                const int outIdx = in->sourceOutputIndex.load();
                if (! juce::isPositiveAndBelow (outIdx, (int) src->outputs.size()))
                    continue;

                juce::DynamicObject::Ptr connObj = new juce::DynamicObject();
                connObj->setProperty ("from", src->id + "." + src->outputs[(size_t) outIdx]->name);
                connObj->setProperty ("to", n->id + "." + in->name);
                connsArray.add (juce::var (connObj.get()));
            }
        }

        root->setProperty ("nodes", nodesArray);
        root->setProperty ("connections", connsArray);
        root->setProperty ("macros", serializeMacros (graph, only));
        return juce::var (root.get());
    }

    juce::DynamicObject::Ptr serializeVoiceBox (const NodeGraph::VoiceBox& box)
    {
        juce::DynamicObject::Ptr o = new juce::DynamicObject();
        o->setProperty ("id", box.id);
        o->setProperty ("x", (double) box.bounds.getX());
        o->setProperty ("y", (double) box.bounds.getY());
        o->setProperty ("w", (double) box.bounds.getWidth());
        o->setProperty ("h", (double) box.bounds.getHeight());
        o->setProperty ("voices", box.voices);
        if (box.restrike)
            o->setProperty ("restrike", true);
        return o;
    }

    /** For text without positions: a voice box is the nodes it holds (fitVoiceBoxes()). */
    void sayWhatItHolds (juce::DynamicObject& boxObject, const NodeGraph& graph, const NodeGraph::VoiceBox& box, const std::function<bool (const Node&)>& only)
    {
        for (auto* key : { "x", "y", "w", "h" })
            boxObject.removeProperty (key);
        juce::Array<juce::var> ids;
        for (auto* n : graph.nodesInVoiceBox (box))
            if (only == nullptr || only (*n))
                ids.add (n->id);
        boxObject.setProperty ("nodes", ids);
    }
}

juce::var serializeGraphToVar (const NodeGraph& graph)
{
    auto root = serializeNodes (graph, {});
    if (graph.latency > 0.0)
        root.getDynamicObject()->setProperty ("latency", graph.latency);
    if (! graph.voiceBoxes.empty())
    {
        juce::Array<juce::var> boxes;
        for (auto& box : graph.voiceBoxes)
            boxes.add (juce::var (serializeVoiceBox (box).get()));
        root.getDynamicObject()->setProperty ("voiceboxes", boxes);
    }
    return root;
}

juce::var serializePartToVar (const NodeGraph& graph, const std::function<bool (const Node&)>& only)
{
    auto root = serializeNodes (graph, only);
    juce::Array<juce::var> boxes;
    for (auto& box : graph.voiceBoxes)
    {
        auto o = serializeVoiceBox (box);
        sayWhatItHolds (*o, graph, box, only);
        if (o->getProperty ("nodes").size() > 0)
            boxes.add (juce::var (o.get()));
    }
    if (! boxes.isEmpty())
        root.getDynamicObject()->setProperty ("voiceboxes", boxes);
    return root;
}

juce::var serializeGraphToRead (const NodeGraph& graph)
{
    auto text = serializeGraphToVar (graph);
    if (auto* boxes = text.getProperty ("voiceboxes", juce::var()).getArray())
        for (int i = 0; i < boxes->size(); ++i)
            sayWhatItHolds (*(*boxes)[i].getDynamicObject(), graph, graph.voiceBoxes[(size_t) i], {});
    return text;
}

juce::String toReadableText (const juce::var& graph)
{
    const auto full = juce::JSON::toString (graph);
    juce::MemoryOutputStream text ((size_t) full.length() + 256);

    // Nearly every number is a float, and written out in full, 0.7 is
    // 0.699999988079071. This writes the shortest that's read back the same.
    const auto shortest = [] (const juce::String& number) -> juce::String
    {
        const double exact = number.getDoubleValue();
        const auto asFloat = (float) exact;
        if (std::abs ((double) asFloat - exact) > 1.0e-12 * std::abs (exact))
            return number;
        for (int places = 1; places <= 9; ++places)
            if (const juce::String shorter (exact, places); juce::exactlyEqual ((float) shorter.getDoubleValue(), asFloat))
                return shorter;
        return number;
    };

    bool inQuotes = false;
    for (auto p = full.getCharPointer(); ! p.isEmpty();)
    {
        const auto c = *p;
        if (! inQuotes && juce::CharacterFunctions::isDigit (c))
        {
            const auto start = p;
            while (juce::CharacterFunctions::isDigit (*p) || *p == '.' || *p == 'e' || *p == 'E' || *p == '-' || *p == '+')
                ++p;
            const juce::String number (start, p);
            text << (number.length() > 8 && number.containsChar ('.') && ! number.containsAnyOf ("eE") ? shortest (number) : number);
            continue;
        }
        if (inQuotes && c == '\\')
            text << juce::String::charToString (p.getAndAdvance()); // and whatever's after it
        else if (c == '"')
            inQuotes = ! inQuotes;
        text << juce::String::charToString (p.getAndAdvance());
    }
    return text.toUTF8();
}

juce::String serializeGraphToText (const NodeGraph& graph)
{
    return toReadableText (serializeGraphToRead (graph));
}

} // namespace gallium
