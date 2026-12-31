#include "Modulation.h"

#include "Arrange.h"
#include "NodeTypes.h"
#include "../Nodes/AudioOutputNode.h"
#include "../Nodes/EnvelopeNode.h"
#include "../Nodes/MathNode.h"
#include "../Nodes/MidiInNode.h"
#include "../Nodes/OscillatorNode.h"
#include "../Nodes/RandomNode.h"
#include "../Nodes/RangeNode.h"
#include "../Nodes/SamplerNode.h"

#include <algorithm>
#include <cmath>

namespace gallium::modulation
{

namespace
{
    const InputPort& portOf (const Node& node, int input) { return *node.inputs[(size_t) input]; }

    /** What the knob is at now. */
    float valueOf (const InputPort& port)
    {
        if (port.mode.load() == InputSourceMode::macro)
            if (const auto* macro = port.macroSource.load())
                return port.macroRangeMin.load() + macro->value.load() * (port.macroRangeMax.load() - port.macroRangeMin.load());
        return port.constantValue.load();
    }

    bool isLfo (const Node& node)
    {
        const auto* osc = dynamic_cast<const OscillatorNode*> (&node);
        return osc != nullptr && osc->getFrequencyMode() == OscillatorNode::FrequencyMode::bpm;
    }

    juce::String nameOf (const Node& node) { return isLfo (node) ? juce::String ("LFO") : node.displayName; }

    /** Turns the whole sound up and down: 1 is all of it, and more would only be louder. */
    bool isLevel (const Node& node, int input)
    {
        const auto& port = portOf (node, input);
        if (const auto* osc = dynamic_cast<const OscillatorNode*> (&node))
            return &port == &osc->volumeInput;
        if (const auto* sampler = dynamic_cast<const SamplerNode*> (&node))
            return &port == &sampler->volumeInput;
        const auto* math = dynamic_cast<const MathNode*> (&node);
        return math != nullptr && math->getOperation() == MathNode::Operation::multiply;
    }

    /** Sets a pitch, which the ear follows far more closely than anything else. */
    bool isPitch (const Node& node, int input)
    {
        const auto& port = portOf (node, input);
        if (const auto* osc = dynamic_cast<const OscillatorNode*> (&node))
            return &port == &osc->detuneInput;
        const auto* sampler = dynamic_cast<const SamplerNode*> (&node);
        return sampler != nullptr && &port == &sampler->speedInput;
    }

    /** How long a delay is: it bends the pitch of what's in it as it moves. */
    bool isDelayTime (const Node& node, int input)
    {
        const auto type = identifyNodeType (node);
        return (type == NodeType::delay || type == NodeType::feedback) && portOf (node, input).name == "Time";
    }

    /** Whether an Envelope straight in it is played note by note (see OscillatorNode::volumeInput). */
    bool playsEnvelopePerNote (const Node& node, int input)
    {
        const auto* osc = dynamic_cast<const OscillatorNode*> (&node);
        return osc != nullptr && &portOf (node, input) == &osc->volumeInput
               && osc->midiInput.mode.load() == InputSourceMode::connection;
    }

    /** Three digits, as anyone would type. */
    float tidy (double x)
    {
        if (std::abs (x) < 1.0e-6)
            return 0.0f;
        const double digit = std::pow (10.0, std::floor (std::log10 (std::abs (x))) - 2.0);
        return (float) (std::round (x / digit) * digit);
    }

    const NodeGraph::VoiceBox* voiceBoxAround (const NodeGraph& graph, const Node& node)
    {
        for (auto& box : graph.voiceBoxes)
            for (const auto* n : graph.nodesInVoiceBox (box))
                if (n == &node)
                    return &box;
        return nullptr;
    }

    /** `node` and everything it hears, nearest first. */
    std::vector<const Node*> heardBy (const Node& node)
    {
        std::vector<const Node*> found { &node };
        for (size_t i = 0; i < found.size(); ++i)
            for (auto& in : found[i]->inputs)
                if (in->mode.load() == InputSourceMode::connection)
                    if (const auto* from = in->sourceNode.load(); from != nullptr && std::find (found.begin(), found.end(), from) == found.end())
                        found.push_back (from);
        return found;
    }

    int midiOutputOf (const Node& node)
    {
        for (int i = 0; i < (int) node.outputs.size(); ++i)
            if (node.outputs[(size_t) i]->kind.load() == SignalKind::midi)
                return i;
        return -1;
    }

    /** The notes that play `target`, or that play what it hears; failing that, the graph's first. */
    struct Notes { Node* node = nullptr; int output = -1; };
    Notes notesFor (const NodeGraph& graph, const Node& target)
    {
        const auto heard = heardBy (target);
        for (const auto* n : heard)
            for (auto& in : n->inputs)
                if (in->acceptsMidi && in->mode.load() == InputSourceMode::connection && in->sourceNode.load() != nullptr)
                    return { in->sourceNode.load(), in->sourceOutputIndex.load() };
        for (const auto* n : heard)
            if (const int output = n != &target ? midiOutputOf (*n) : -1; output >= 0)
                return { graph.findNode (n->id), output };
        for (auto& n : graph.getNodes())
        {
            // Not from something that hears the target: that's a loop.
            const auto hears = heardBy (*n);
            if (const int output = midiOutputOf (*n); output >= 0 && std::find (hears.begin(), hears.end(), &target) == hears.end())
                return { n.get(), output };
        }
        return {};
    }

    std::shared_ptr<RangeNode> makeRange (const NodeGraph& graph, const Sweep& sweep, bool fromNothing)
    {
        auto range = std::make_shared<RangeNode> (graph.generateUniqueId ("range"));
        range->minInput.constantValue = sweep.min;
        range->maxInput.constantValue = sweep.max;
        range->midInput.constantValue = sweep.mid;
        range->setLogMode (sweep.log);
        range->setFromZero (fromNothing);
        return range;
    }

    /** What an output is already moving: "Volume", say, through a Range or not. Empty if nothing. */
    juce::String whatIsMovedBy (const NodeGraph& graph, const Node& source, int output, int stepsLeft = 8)
    {
        if (stepsLeft == 0) // round in circles, through a Delay
            return {};
        for (auto& n : graph.getNodes())
            for (auto& in : n->inputs)
                if (in->mode.load() == InputSourceMode::connection && in->sourceNode.load() == &source && in->sourceOutputIndex.load() == output)
                {
                    if (dynamic_cast<const RangeNode*> (n.get()) == nullptr && dynamic_cast<const MathNode*> (n.get()) == nullptr)
                        return in->getLabel();
                    if (const auto through = whatIsMovedBy (graph, *n, 0, stepsLeft - 1); through.isNotEmpty())
                        return through;
                }
        return {};
    }
}

Sweep sweepFor (const Node& node, int input, const Travel& travel, bool fromNothing)
{
    const double value = valueOf (portOf (node, input));
    double low = 0.0, high = 1.0, middle = 0.5;
    bool log = false;

    if (isLevel (node, input))
    {
        high = juce::exactlyEqual (value, 0.0) ? 1.0 : value;
        low = fromNothing ? 0.0 : 0.5 * high;
        middle = 0.5 * (low + high);
    }
    else if (isPitch (node, input) && ! fromNothing) // a vibrato: 20 cents each way
    {
        const bool isSpeed = dynamic_cast<const SamplerNode*> (&node) != nullptr;
        const double by = isSpeed ? 0.0116 * juce::jmax (0.1, std::abs (value)) : 20.0;
        low = value - by;
        high = value + by;
        middle = value;
    }
    else if (isPitch (node, input)) // from an octave up
    {
        low = value;
        high = dynamic_cast<const SamplerNode*> (&node) != nullptr ? value + juce::jmax (0.1, std::abs (value)) : value + 1200.0;
        middle = 0.5 * (low + high);
    }
    else if (isDelayTime (node, input) && ! fromNothing) // a chorus
    {
        const double by = juce::jmin (value, juce::jmax (1.0, 0.01 * std::abs (value)));
        low = value - by;
        high = value + by;
        middle = value;
    }
    else if (travel.has_value())
    {
        // By how far along the slider it is, so it's as much to the ear
        // wherever the knob is.
        const double at = travel->convertTo0to1 (travel->getRange().clipValue (value));
        double from, to;
        if (fromNothing)
        {
            constexpr double up = 0.4;
            const bool isNearTop = at > 0.75;
            from = isNearTop ? at - up : at;
            to = isNearTop ? at : juce::jmin (1.0, at + up);
        }
        else
        {
            constexpr double eachWay = 0.15;
            from = juce::jlimit (0.0, 1.0 - 2.0 * eachWay, at - eachWay);
            to = from + 2.0 * eachWay;
        }
        low = travel->convertFrom0to1 (from);
        high = travel->convertFrom0to1 (to);
        middle = travel->convertFrom0to1 (0.5 * (from + to));
        log = ! juce::exactlyEqual (travel->skew, 1.0);
    }
    else
    {
        const double by = juce::exactlyEqual (value, 0.0) ? 1.0 : std::abs (value) * (fromNothing ? 1.0 : 0.5);
        low = fromNothing ? value : value - by;
        high = value + by;
        middle = 0.5 * (low + high);
    }

    Sweep sweep { tidy (low), tidy (high), tidy (middle), log };
    if (! (sweep.min < sweep.max))
        sweep = { (float) low, (float) high, (float) middle, log };
    return sweep;
}

Swing swingOf (const Node& node, int output)
{
    if (! juce::isPositiveAndBelow (output, (int) node.outputs.size()))
        return Swing::none;
    const auto& out = *node.outputs[(size_t) output];
    if (out.kind.load() == SignalKind::audio || dynamic_cast<const RandomNode*> (&node) != nullptr)
        return Swing::bothWays;
    if (dynamic_cast<const EnvelopeNode*> (&node) != nullptr)
        return Swing::upwards;
    if (out.kind.load() == SignalKind::value && midiOutputOf (node) >= 0)
        for (const auto* name : { "Gate", "Velocity", "Mod Wheel", "Pressure", "CC" })
            if (out.name == name)
                return Swing::upwards;
    return Swing::none;
}

std::vector<Source> sourcesFor (const NodeGraph& graph, const Node& target, int input)
{
    const auto* box = voiceBoxAround (graph, target);
    std::vector<Source> found, played;

    for (auto& n : graph.getNodes())
    {
        const bool isMover = dynamic_cast<const EnvelopeNode*> (n.get()) != nullptr || dynamic_cast<const RandomNode*> (n.get()) != nullptr || isLfo (*n);
        const auto* midiIn = dynamic_cast<const MidiInNode*> (n.get());
        if (! isMover && midiIn == nullptr)
            continue;
        const auto* around = voiceBoxAround (graph, *n);
        const auto heard = heardBy (*n);
        if ((around != nullptr && around != box) || std::find (heard.begin(), heard.end(), &target) != heard.end())
            continue;

        if (isMover)
        {
            const auto moves = whatIsMovedBy (graph, *n, 0);
            found.push_back ({ n->id, 0, nameOf (*n) + (moves.isNotEmpty() ? " (" + moves + ")" : juce::String()) });
        }
        else
            for (auto* out : { &midiIn->velocityOutput, &midiIn->modWheelOutput, &midiIn->pressureOutput })
                for (int i = 0; i < (int) n->outputs.size(); ++i)
                    if (n->outputs[(size_t) i].get() == out)
                        played.push_back ({ n->id, i, out->name });
    }

    found.insert (found.end(), played.begin(), played.end());

    // Two of the same name are told apart by their ids.
    std::vector<bool> isShared (found.size());
    for (size_t i = 0; i < found.size(); ++i)
        isShared[i] = std::count_if (found.begin(), found.end(), [&] (const Source& s) { return s.name == found[i].name; }) > 1;
    for (size_t i = 0; i < found.size(); ++i)
        if (isShared[i])
            found[i].name << ", " << found[i].nodeId;

    // What moves it already isn't a choice.
    const auto& port = portOf (target, input);
    if (port.mode.load() == InputSourceMode::connection)
        found.erase (std::remove_if (found.begin(), found.end(), [&] (const Source& s)
        {
            const auto* from = port.sourceNode.load();
            return from != nullptr && from->id == s.nodeId && port.sourceOutputIndex.load() == s.output;
        }), found.end());
    return found;
}

bool canMove (const Node& node, int input)
{
    if (! juce::isPositiveAndBelow (input, (int) node.inputs.size()) || dynamic_cast<const AudioOutputNode*> (&node) != nullptr)
        return false;
    const auto& port = portOf (node, input);
    if (port.acceptsMidi || port.signalOnly || port.mode.load() == InputSourceMode::midi)
        return false;
    // Its Envelope is played note by note, which it wouldn't be through a Math.
    return ! (port.mode.load() == InputSourceMode::connection && playsEnvelopePerNote (node, input)
              && dynamic_cast<const EnvelopeNode*> (port.sourceNode.load()) != nullptr);
}

juce::String whatMoves (const Node& node, int input)
{
    const auto* from = portOf (node, input).mode.load() == InputSourceMode::connection ? portOf (node, input).sourceNode.load() : nullptr;
    if (from == nullptr)
        return {};
    juce::StringArray names;
    for (const auto* n : heardBy (*from))
        if (dynamic_cast<const EnvelopeNode*> (n) != nullptr || dynamic_cast<const RandomNode*> (n) != nullptr || isLfo (*n))
            names.addIfNotAlreadyThere (nameOf (*n));
    if (names.isEmpty())
        return from->displayName;
    if (names.size() > 2)
        return "several nodes";
    return names.joinIntoString (" and ");
}

namespace
{
    /** An input that's to be moved, and by how much: the target's own, or, if
        something moves that already, the free side of a Math that's put in front. */
    struct Place
    {
        Node* node;
        int input;
        Sweep sweep;
        Node* math = nullptr; // if there is one
    };

    Place makePlace (NodeGraph& graph, Node& target, int input, const Travel& travel, bool fromNothing)
    {
        auto& port = *target.inputs[(size_t) input];
        auto sweep = sweepFor (target, input, travel, fromNothing);
        auto* before = port.mode.load() == InputSourceMode::connection ? port.sourceNode.load() : nullptr;
        if (before == nullptr)
            return { &target, input, sweep };

        // On top of what moves it already: a pitch or a level goes up and down
        // by as many times as it would have, and anything else by as much.
        const float value = valueOf (port), whole = isLevel (target, input) ? (juce::exactlyEqual (value, 0.0f) ? 1.0f : value) : value;
        const bool isTimes = (sweep.log || isLevel (target, input)) && whole > 0.0f;
        const auto relative = [&] (float x) { return tidy (isTimes ? x / whole : x - value); };
        sweep = { relative (sweep.min), relative (sweep.max), relative (sweep.mid), sweep.log };

        auto math = std::make_shared<MathNode> (graph.generateUniqueId ("math"));
        math->setOperation (isTimes ? MathNode::Operation::multiply : MathNode::Operation::add);
        auto& added = graph.addNode (math);
        graph.connect (before->id, port.sourceOutputIndex.load(), added.id, 0);
        graph.connect (added.id, 0, target.id, input);
        placeBefore (graph, { &added }, target, before, true);
        return { &added, 1, sweep, &added };
    }
}

std::vector<Node*> add (NodeGraph& graph, Kind kind, Node& target, int input, const Travel& travel)
{
    if (! canMove (target, input))
        return {};

    const bool isEnvelope = kind == Kind::envelope;
    auto notes = isEnvelope ? notesFor (graph, target) : Notes();
    const auto place = makePlace (graph, target, input, travel, isEnvelope);
    std::vector<Node*> chain;
    const auto put = [&] (std::shared_ptr<Node> node) -> Node&
    {
        auto& added = graph.addNode (std::move (node));
        chain.push_back (&added);
        return added;
    };

    bool isNewKeyboard = false;
    if (isEnvelope)
    {
        if (notes.node == nullptr)
        {
            auto& midiIn = put (std::make_shared<MidiInNode> (graph.generateUniqueId ("midi-in")));
            notes = { &midiIn, midiOutputOf (midiIn) };
            isNewKeyboard = true;
        }
        auto envelope = std::make_shared<EnvelopeNode> (graph.generateUniqueId ("envelope"));
        if (isPitch (target, input)) // down to the note, and it stays there
            envelope->sustainInput.constantValue = 0.0f;
        auto& added = put (envelope);
        for (int i = 0; i < (int) added.inputs.size(); ++i)
            if (added.inputs[(size_t) i]->acceptsMidi)
                graph.connect (notes.node->id, notes.output, added.id, i);
    }
    else
    {
        auto lfo = std::make_shared<OscillatorNode> (graph.generateUniqueId ("lfo"));
        lfo->setWaveform (OscillatorNode::Waveform::sine);
        lfo->setFrequencyMode (OscillatorNode::FrequencyMode::bpm);
        lfo->chooseNoteLength (1.0); // a 1/4 note
        lfo->setFullRange (true);
        put (lfo);
    }

    if (! (isEnvelope && (place.sweep.isWhole() || playsEnvelopePerNote (*place.node, place.input))))
    {
        auto& source = *chain.back();
        auto& range = put (makeRange (graph, place.sweep, isEnvelope));
        graph.connect (source.id, 0, range.id, 0);
    }
    graph.connect (chain.back()->id, 0, place.node->id, place.input);

    // An LFO is one for every note, so it stays out of a voice box; in one, each note has its own Envelope.
    placeBefore (graph, chain, *place.node, isNewKeyboard ? nullptr : notes.node, isEnvelope);
    if (place.math != nullptr)
        chain.push_back (place.math);
    return chain;
}

Connected connect (NodeGraph& graph, Node& source, int output, Node& target, int input, const Travel& travel)
{
    if (! canMove (target, input))
        return {};
    const auto swing = swingOf (source, output);
    if (swing == Swing::none)
        return { graph.connect (source.id, output, target.id, input), {} };

    const auto place = makePlace (graph, target, input, travel, swing == Swing::upwards);
    std::vector<Node*> added;
    if (dynamic_cast<const EnvelopeNode*> (&source) != nullptr && (place.sweep.isWhole() || playsEnvelopePerNote (*place.node, place.input)))
    {
        graph.connect (source.id, output, place.node->id, place.input);
    }
    else
    {
        auto& range = graph.addNode (makeRange (graph, place.sweep, swing == Swing::upwards));
        graph.connect (source.id, output, range.id, 0);
        graph.connect (range.id, 0, place.node->id, place.input);
        placeBefore (graph, { &range }, *place.node, &source, voiceBoxAround (graph, source) != nullptr);
        added.push_back (&range);
    }
    if (place.math != nullptr)
        added.push_back (place.math);
    return { true, added };
}

} // namespace gallium::modulation
