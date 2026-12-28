#include "TailLength.h"
#include "../Nodes/ArpeggiatorNode.h"
#include "../Nodes/AudioToMidiNode.h"
#include "../Nodes/AudioInputNode.h"
#include "../Nodes/AudioOutputNode.h"
#include "../Nodes/DelayNode.h"
#include "../Nodes/EnvelopeNode.h"
#include "../Nodes/FilterNode.h"
#include "../Nodes/ShaperNode.h"
#include "../Nodes/FeedbackNode.h"
#include "../Nodes/GraphIONodes.h"
#include "../Nodes/MathNode.h"
#include "../Nodes/MidiInNode.h"
#include "../Nodes/OscillatorNode.h"
#include "../Nodes/RandomNode.h"
#include "../Nodes/RangeNode.h"
#include "../Nodes/ConstantNode.h"
#include "../Nodes/SamplerNode.h"
#include "../Nodes/SubgraphNode.h"
#include "VoiceGroup.h"

#include <cmath>
#include <limits>
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace gallium
{
namespace
{
    struct Bounds { double lo, hi; };

    bool isConnected (const InputPort& port)
    {
        return ! port.recorded
            && port.mode.load (std::memory_order_relaxed) == InputSourceMode::connection
            && port.sourceNode.load (std::memory_order_relaxed) != nullptr;
    }

    /** Everything about the flattened graph the estimates below need. */
    struct Analysis
    {
        std::vector<std::shared_ptr<Node>> nodes;

        // node -> (node it feeds, the input it arrives at)
        std::unordered_map<const Node*, std::vector<std::pair<const Node*, const InputPort*>>> feeds;

        // A Subgraph node's signal input -> the inner Graph Input node behind it, and back.
        std::unordered_map<const InputPort*, const Node*> innerInputFor;
        std::unordered_map<const Node*, const InputPort*> outerInputFor;

        explicit Analysis (const NodeGraph& graph) : nodes (graph.collectRunnableNodes())
        {
            for (const auto& n : nodes)
            {
                for (const auto& in : n->inputs)
                    if (isConnected (*in))
                        feeds[in->sourceNode.load (std::memory_order_relaxed)].push_back ({ n.get(), in.get() });

                if (auto* sub = dynamic_cast<const SubgraphNode*> (n.get()))
                {
                    for (const auto& out : sub->getOutputNodes())
                        feeds[out.get()].push_back ({ n.get(), nullptr }); // what's inside comes out of the Subgraph node

                    const auto iface = SubgraphNode::computeInterface (sub->getInnerGraph());
                    for (size_t i = 0; i < iface.inputs.size() && i < sub->inputs.size(); ++i)
                        if (auto& gi = iface.inputs[i].target.graphInput)
                        {
                            innerInputFor[sub->inputs[i].get()] = gi.get();
                            outerInputFor[gi.get()] = sub->inputs[i].get();
                        }
                }
            }
        }

        // ---- the range a value can take ---------------------------------

        std::optional<Bounds> boundsOf (const InputPort& port, int depth = 0) const
        {
            switch (port.mode.load (std::memory_order_relaxed))
            {
                case InputSourceMode::constant:
                {
                    const double c = port.constantValue.load (std::memory_order_relaxed);
                    return Bounds { c, c };
                }
                case InputSourceMode::macro:
                {
                    const double a = port.macroRangeMin.load (std::memory_order_relaxed);
                    const double b = port.macroRangeMax.load (std::memory_order_relaxed);
                    return Bounds { juce::jmin (a, b), juce::jmax (a, b) };
                }
                case InputSourceMode::connection:
                    return depth < 16 ? boundsOf (port.sourceNode.load (std::memory_order_relaxed), depth + 1) : std::nullopt;
                default:
                    return std::nullopt;
            }
        }

        std::optional<Bounds> boundsOf (const Node* n, int depth) const
        {
            if (n == nullptr)
                return std::nullopt;
            if (dynamic_cast<const OscillatorNode*> (n) != nullptr || dynamic_cast<const RandomNode*> (n) != nullptr)
                return Bounds { -1.0, 1.0 };
            if (dynamic_cast<const EnvelopeNode*> (n) != nullptr)
                return Bounds { 0.0, 1.0 };
            if (auto* range = dynamic_cast<const RangeNode*> (n))
            {
                const auto a = boundsOf (range->minInput, depth), b = boundsOf (range->maxInput, depth);
                if (! a || ! b)
                    return std::nullopt;
                return Bounds { juce::jmin (a->lo, b->lo), juce::jmax (a->hi, b->hi) };
            }
            if (auto* math = dynamic_cast<const MathNode*> (n); math != nullptr && math->inputs.size() >= 2)
            {
                const auto a = boundsOf (*math->inputs[0], depth), b = boundsOf (*math->inputs[1], depth);
                if (! a || ! b)
                    return std::nullopt;
                switch (math->getOperation())
                {
                    case MathNode::Operation::add:      return Bounds { a->lo + b->lo, a->hi + b->hi };
                    case MathNode::Operation::subtract: return Bounds { a->lo - b->hi, a->hi - b->lo };
                    case MathNode::Operation::multiply:
                    {
                        const double p[] = { a->lo * b->lo, a->lo * b->hi, a->hi * b->lo, a->hi * b->hi };
                        return Bounds { *std::min_element (std::begin (p), std::end (p)), *std::max_element (std::begin (p), std::end (p)) };
                    }
                    default: return std::nullopt;
                }
            }
            if (auto it = outerInputFor.find (n); it != outerInputFor.end())
                return boundsOf (*it->second, depth); // a Graph Input carries what's wired to its socket outside
            return std::nullopt;
        }

        // The largest value `port` can take (its magnitude, if asked), or
        // `unknown` when that can't be told from the patch.
        double largest (const InputPort& port, double unknown, bool magnitude = false) const
        {
            const auto b = boundsOf (port);
            if (! b)
                return unknown;
            return magnitude ? juce::jmax (std::abs (b->lo), std::abs (b->hi)) : b->hi;
        }

        // ---- driven by the host? ----------------------------------------

        /** Whether a MIDI socket's notes are the host's: any are, but the
            ones an Audio to MIDI makes from something that runs by itself. */
        bool notesFromHost (const InputPort& midi, std::unordered_set<const Node*>& visiting) const
        {
            const Node* n = midi.sourceNode.load (std::memory_order_relaxed);
            for (int i = 0; n != nullptr && i < 64; ++i)
            {
                if (auto it = outerInputFor.find (n); it != outerInputFor.end())
                    n = it->second->sourceNode.load (std::memory_order_relaxed); // a Graph Input: what's wired to it outside
                else if (auto* arp = dynamic_cast<const ArpeggiatorNode*> (n))
                    n = arp->midiInput.sourceNode.load (std::memory_order_relaxed);
                else
                    break;
            }
            return dynamic_cast<const AudioToMidiNode*> (n) == nullptr || drivenByHost (n, visiting);
        }

        // Silent unless the host plays notes or sends audio: the audio input,
        // MIDI, an Oscillator following MIDI, an Envelope triggered by MIDI
        // or by something itself driven by the host.
        bool drivenByHost (const Node* n, std::unordered_set<const Node*>& visiting) const
        {
            if (n == nullptr || ! visiting.insert (n).second)
                return false;
            if (dynamic_cast<const AudioInputNode*> (n) != nullptr || dynamic_cast<const MidiInNode*> (n) != nullptr
                || dynamic_cast<const VoiceMidiNode*> (n) != nullptr)
                return true;
            if (auto* arp = dynamic_cast<const ArpeggiatorNode*> (n)) // plays only while something holds keys
                return notesFromHost (arp->midiInput, visiting);
            if (auto* listener = dynamic_cast<const AudioToMidiNode*> (n)) // plays only while there's something to hear
                return ! isConnected (listener->audioInput)
                    || drivenByHost (listener->audioInput.sourceNode.load (std::memory_order_relaxed), visiting);
            if (auto it = outerInputFor.find (n); it != outerInputFor.end())
                return isConnected (*it->second) && drivenByHost (it->second->sourceNode.load (std::memory_order_relaxed), visiting);
            if (auto* osc = dynamic_cast<const OscillatorNode*> (n))
                return (isConnected (osc->midiInput) && notesFromHost (osc->midiInput, visiting))
                    || (osc->frequencyInput.mode.load (std::memory_order_relaxed) == InputSourceMode::midi
                        && osc->frequencyInput.midiType.load (std::memory_order_relaxed) == MidiSourceType::noteFrequencyHz);
            if (auto* env = dynamic_cast<const EnvelopeNode*> (n))
            {
                // Either trigger opens it, so it's the host's only if nothing else can.
                const bool gateWired = isConnected (env->gateInput);
                if (gateWired && ! drivenByHost (env->gateInput.sourceNode.load (std::memory_order_relaxed), visiting))
                    return false;
                return gateWired || (isConnected (env->midiInput) && notesFromHost (env->midiInput, visiting)) || env->followMidi.load (std::memory_order_relaxed);
            }
            if (auto* sub = dynamic_cast<const SubgraphNode*> (n))
            {
                for (const auto& out : sub->getOutputNodes())
                    if (drivenByHost (out.get(), visiting))
                        return true;
            }
            // Anything else: driven if what feeds it is (a gain applied to an envelope, say).
            for (const auto& in : n->inputs)
                if (isConnected (*in) && drivenByHost (in->sourceNode.load (std::memory_order_relaxed), visiting))
                    return true;
            return false;
        }

        bool drivenByHost (const Node* n) const
        {
            std::unordered_set<const Node*> visiting;
            return drivenByHost (n, visiting);
        }

        // The gain once round a feedback loop through `delay` (multiplies by
        // a known amount along the way), or nullopt if the loop isn't found
        // or its gain can't be told. First path found.
        std::optional<double> loopGain (const Node* delay) const
        {
            struct Step { const Node* node; double gain; };
            std::vector<Step> stack { { delay, 1.0 } };
            std::unordered_set<const Node*> seen;
            while (! stack.empty())
            {
                const auto step = stack.back();
                stack.pop_back();
                const auto it = feeds.find (step.node);
                if (it == feeds.end())
                    continue;
                for (const auto& [next, port] : it->second)
                {
                    double gain = step.gain;
                    if (auto* math = dynamic_cast<const MathNode*> (next); math != nullptr && math->getOperation() == MathNode::Operation::multiply)
                        for (const auto& other : next->inputs)
                            if (other.get() != port)
                            {
                                const auto b = boundsOf (*other);
                                gain *= b ? juce::jmax (std::abs (b->lo), std::abs (b->hi)) : 1.0;
                            }
                    if (next == delay)
                        return gain;
                    const Node* target = next;
                    if (auto inner = innerInputFor.find (port); inner != innerInputFor.end())
                        target = inner->second;
                    if (seen.insert (target).second)
                        stack.push_back ({ target, gain });
                }
            }
            return std::nullopt;
        }

        bool inLoop (const Node* n) const
        {
            std::vector<const Node*> stack { n };
            std::unordered_set<const Node*> seen;
            while (! stack.empty())
            {
                const auto* cur = stack.back();
                stack.pop_back();
                const auto it = feeds.find (cur);
                if (it == feeds.end())
                    continue;
                for (const auto& [next, port] : it->second)
                {
                    if (next == n)
                        return true;
                    const Node* target = next;
                    if (auto inner = innerInputFor.find (port); inner != innerInputFor.end())
                        target = inner->second;
                    if (seen.insert (target).second)
                        stack.push_back (target);
                }
            }
            return false;
        }
    };
}

namespace
{
    constexpr double unlimited = std::numeric_limits<double>::infinity();

    // A walker result: seconds, or `constant` for a value that never changes
    // (an unwired input, or a Graph Input whose socket is unwired) -- never
    // sound itself, and never what silences a multiply.
    constexpr double constant = -1.0;
    double asFactor (double t) { return t < 0.0 ? unlimited : t; }
    double asSound (double t)  { return t < 0.0 ? 0.0 : t; }

    /** How long each node's output can go on sounding after the host stops
        sending notes and audio. See TailLength.h for the rules. */
    struct TailWalker
    {
        const Analysis& a;
        juce::StringArray* why;
        std::unordered_map<const Node*, double> memo;
        std::unordered_set<const Node*> onStack;
        double voiceLife = 0.0; // the longest Envelope release: a voice plays on until its envelopes finish

        TailWalker (const Analysis& analysis, juce::StringArray* reasons) : a (analysis), why (reasons)
        {
            for (const auto& n : a.nodes)
                if (auto* env = dynamic_cast<const EnvelopeNode*> (n.get()))
                    voiceLife = juce::jmax (voiceLife, juce::jlimit (0.0, (double) EnvelopeNode::maxTimeMs,
                                                                     a.largest (env->releaseInput, EnvelopeNode::maxTimeMs)) / 1000.0);
        }

        void note (const Node& n, const juce::String& what, double seconds) const
        {
            if (why != nullptr && seconds >= 0.01)
                why->add (n.id + " (" + n.displayName + "): " + what + " "
                          + (std::isinf (seconds) ? juce::String ("unlimited") : juce::String (seconds, 2) + " s"));
        }

        // An input's tail: what's wired to it, or `constant` when nothing is.
        double ofPort (const InputPort& port)
        {
            if (! isConnected (port))
                return constant;
            return of (port.sourceNode.load (std::memory_order_relaxed));
        }
        double sound (const InputPort& port) { return asSound (ofPort (port)); }

        double of (const Node* n)
        {
            if (n == nullptr)
                return 0.0;
            if (auto it = memo.find (n); it != memo.end())
                return it->second;
            if (onStack.count (n) != 0)
                return 0.0; // round a feedback loop: its repeats are counted where the loop's delay is
            onStack.insert (n);
            const double t = compute (n);
            onStack.erase (n);
            memo[n] = t;
            return t;
        }

        double compute (const Node* n)
        {
            if (dynamic_cast<const AudioInputNode*> (n) != nullptr)
                return 0.0; // stops when the host stops

            if (dynamic_cast<const MidiInNode*> (n) != nullptr || dynamic_cast<const ArpeggiatorNode*> (n) != nullptr
                || dynamic_cast<const AudioToMidiNode*> (n) != nullptr
                || dynamic_cast<const VoiceMidiNode*> (n) != nullptr)
                return constant; // pitch, velocity, CCs hold their last value (only Gate drops; counting it as held errs long)

            if (auto it = a.outerInputFor.find (n); it != a.outerInputFor.end())
                return ofPort (*it->second); // a Graph Input: whatever's wired to its socket outside, or constant

            if (auto* out = dynamic_cast<const GraphOutputNode*> (n))
                return ofPort (out->input);

            if (auto* sub = dynamic_cast<const SubgraphNode*> (n))
            {
                double t = 0.0;
                for (const auto& out : sub->getOutputNodes())
                    t = juce::jmax (t, asSound (of (out.get())));
                return t;
            }

            if (auto* env = dynamic_cast<const EnvelopeNode*> (n))
            {
                const double release = juce::jlimit (0.0, (double) EnvelopeNode::maxTimeMs, a.largest (env->releaseInput, EnvelopeNode::maxTimeMs)) / 1000.0;
                note (*n, "release", release);
                return a.drivenByHost (n) ? release : unlimited; // one its own clock triggers never stops
            }

            if (auto* osc = dynamic_cast<const OscillatorNode*> (n))
            {
                // Playing a note: as long as its voice plays on. Free-running
                // (not following MIDI): forever. Either way, a wired Volume
                // works like a VCA -- it's silent once that is.
                const double running = a.drivenByHost (n) ? voiceLife : unlimited;
                return isConnected (osc->volumeInput) ? juce::jmin (running, asFactor (ofPort (osc->volumeInput))) : running;
            }

            if (dynamic_cast<const RandomNode*> (n) != nullptr)
                return a.drivenByHost (n) ? voiceLife : unlimited;

            if (auto* sampler = dynamic_cast<const SamplerNode*> (n))
            {
                auto sample = sampler->getCurrentSample();
                if (sample == nullptr)
                    return 0.0;
                if (sampler->loop.load (std::memory_order_relaxed))
                {
                    std::unordered_set<const Node*> seen;
                    if (sampler->playOnlyWhileMidiHeld.load (std::memory_order_relaxed) && isConnected (sampler->midiInput)
                        && a.notesFromHost (sampler->midiInput, seen))
                        return SamplerNode::recordingReleaseSeconds; // stops with its key
                    note (*n, "looping sample", maxTailSeconds);
                    return isConnected (sampler->midiInput) ? maxTailSeconds : unlimited;
                }
                std::unordered_set<const Node*> visiting;
                if (isConnected (sampler->midiInput) && ! a.notesFromHost (sampler->midiInput, visiting))
                    return unlimited; // played again and again by something that never stops
                const double length = sample->sampleRate > 0.0 ? sample->numFrames / sample->sampleRate : 0.0;
                note (*n, "sample", length);
                return length;
            }

            if (auto* math = dynamic_cast<const MathNode*> (n); math != nullptr && math->inputs.size() >= 2)
            {
                const double x = ofPort (*math->inputs[0]), y = ofPort (*math->inputs[1]);
                if (x < 0.0 && y < 0.0)
                    return constant;
                switch (math->getOperation())
                {
                    case MathNode::Operation::multiply: // silent once either side is (a VCA)
                        return juce::jmin (asFactor (x), asFactor (y));
                    case MathNode::Operation::divide:
                        return asSound (x);
                    default:
                        return juce::jmax (asSound (x), asSound (y));
                }
            }

            if (auto* filter = dynamic_cast<const FilterNode*> (n))
                return sound (filter->audioInput) + 0.05; // a little ringing

            if (auto* shaper = dynamic_cast<const ShaperNode*> (n))
                return sound (shaper->audioInput) + 0.01;

            // A level that's always there (or a macro's), not a sound that ends:
            // a sound multiplied by one lasts as long as the sound does.
            if (auto* fixed = dynamic_cast<const ConstantNode*> (n))
                return ofPort (fixed->valueInput);

            if (auto* range = dynamic_cast<const RangeNode*> (n))
                return ofPort (range->valueInput);

            if (auto* delay = dynamic_cast<const DelayNode*> (n))
            {
                double ms = 0.0;
                switch (delay->getTimeMode())
                {
                    case DelayNode::TimeMode::milliseconds: ms = a.largest (delay->timeInput, DelayNode::maxDelayMs); break;
                    case DelayNode::TimeMode::samples:      ms = a.largest (delay->timeInput, 96000.0) / 48.0; break; // as if at 48 kHz
                    case DelayNode::TimeMode::bpm:
                    default:                                ms = juce::jmax ((double) delay->getLastEffectiveDelayMs(), a.largest (delay->timeInput, DelayNode::maxDelayMs)); break;
                }
                ms = juce::jlimit (0.0, (double) DelayNode::maxDelayMs, ms);
                double repeats = 1.0;
                if (a.inLoop (n))
                {
                    const auto g = a.loopGain (n);
                    repeats = (g && *g < 0.999) ? juce::jmin (200.0, 1.0 + 3.0 / -std::log10 (juce::jmax (1.0e-6, *g))) : 20.0;
                }
                const double own = repeats * ms / 1000.0;
                note (*n, repeats > 1.0 ? "delay in a loop (" + juce::String (repeats, 0) + " repeats)" : juce::String ("delay"), own);
                return sound (delay->audioInput) + own;
            }

            if (auto* fb = dynamic_cast<const FeedbackNode*> (n))
            {
                const double ms = juce::jlimit (1.0, (double) FeedbackNode::maxDelayMs, a.largest (fb->timeInput, FeedbackNode::maxDelayMs));
                const double amount = juce::jlimit (0.0, (double) FeedbackNode::maxFeedback, a.largest (fb->feedbackInput, FeedbackNode::maxFeedback, true));
                // Repeats until they're 60 dB down: amount^repeats = 0.001.
                const double repeats = amount > 1.0e-3 ? 1.0 + 3.0 / -std::log10 (amount) : 1.0;
                note (*n, "feedback decay", repeats * ms / 1000.0);
                return sound (fb->audioInput) + repeats * ms / 1000.0;
            }

            if (auto* out = dynamic_cast<const AudioOutputNode*> (n))
                return juce::jmax (sound (out->leftInput), sound (out->rightInput));

            double t = 0.0; // anything else: as long as whatever feeds it
            for (const auto& in : n->inputs)
                t = juce::jmax (t, sound (*in));
            return t;
        }
    };

    double patchTail (const NodeGraph& graph, juce::StringArray* why)
    {
        const Analysis a (graph);
        TailWalker walker (a, why);
        double t = 0.0;
        for (const auto& n : a.nodes)
            if (dynamic_cast<const AudioOutputNode*> (n.get()) != nullptr)
                t = juce::jmax (t, asSound (walker.of (n.get())));
        return t;
    }
}

bool playsWithoutInput (const NodeGraph& graph)
{
    return std::isinf (patchTail (graph, nullptr));
}

double estimateTailSeconds (const NodeGraph& graph, juce::StringArray* why)
{
    const double t = patchTail (graph, why);
    if (std::isinf (t))
    {
        if (why != nullptr)
            why->add ("plays without input: unlimited");
        return t;
    }
    return juce::jlimit (0.0, maxTailSeconds, t);
}

} // namespace gallium
