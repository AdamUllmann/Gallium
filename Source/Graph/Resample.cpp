#include "Resample.h"
#include "Arrange.h"
#include "GraphEngine.h"
#include "GraphText.h"
#include "Recordings.h"
#include "../Nodes/ArpeggiatorNode.h"
#include "../Nodes/AudioInputNode.h"
#include "../Nodes/AudioOutputNode.h"
#include "../Nodes/AudioToMidiNode.h"
#include "../Nodes/CommentNode.h"
#include "../Nodes/ConstantNode.h"
#include "../Nodes/GraphIONodes.h"
#include "../Nodes/MidiInNode.h"
#include "../Nodes/OscillatorNode.h"
#include "../Nodes/RandomNode.h"
#include "../Nodes/RecordingTapNode.h"
#include "../Nodes/SubgraphNode.h"
#include "../Nodes/VisualizerNode.h"

#include <cmath>
#include <functional>
#include <unordered_set>
#include <utility>

namespace gallium::resample
{

namespace
{
    bool isWired (const InputPort& in)
    {
        return in.mode.load() == InputSourceMode::connection && in.sourceNode.load() != nullptr;
    }

    bool readsAMacro (const Node& n)
    {
        return std::any_of (n.inputs.begin(), n.inputs.end(), [] (const auto& in) { return in->mode.load() == InputSourceMode::macro; });
    }

    /** Everything behind some outputs of one graph, there and, if it's a
        subgraph, in the graphs round it, as far as that feeds it. */
    class Behind
    {
    public:
        Behind (const Project& project, const GraphPath& path)
        {
            levels.push_back ({ &project.getRoot(), nullptr, {}, false });
            for (const auto& id : path)
            {
                const auto* sub = dynamic_cast<const SubgraphNode*> (levels.back().graph->findNode (id));
                if (sub == nullptr)
                    return;
                levels.push_back ({ &sub->getInnerGraph(), sub, {}, false });
            }
            found = true;
        }

        /** The path led somewhere. */
        bool found = false;

        void add (const Node* source) { need (levels.size() - 1, source); }

        bool contains (const Node* n) const
        {
            return std::any_of (levels.begin(), levels.end(), [n] (const Level& l) { return l.nodes.count (n) > 0; });
        }

        /** Calls fn for every node in it, those in whole subgraphs too. */
        void forEach (const std::function<void (const Node&)>& fn) const
        {
            for (size_t i = 0; i < levels.size(); ++i)
                for (const auto& n : levels[i].graph->getNodes())
                    if (levels[i].nodes.count (n.get()) > 0)
                    {
                        fn (*n);
                        if (auto* sub = dynamic_cast<const SubgraphNode*> (n.get()); sub != nullptr && ! isAround (i, *sub))
                            forAllIn (sub->getInnerGraph(), fn);
                    }
        }

        /** It as a project of its own, with `pathThere` leading to the graph it was asked about. */
        juce::String asProject (GraphPath& pathThere) const
        {
            juce::DynamicObject::Ptr graphs = new juce::DynamicObject();
            for (size_t i = 1; i < levels.size(); ++i)
            {
                pathThere.add (levels[i].inside->id);
                graphs->setProperty ("around-" + juce::String ((int) i), contentOf (i, *graphs));
            }

            juce::DynamicObject::Ptr all = new juce::DynamicObject();
            all->setProperty ("format", "gallium-project");
            all->setProperty ("version", Project::formatVersion);
            all->setProperty ("name", "Recording");
            all->setProperty ("root", contentOf (0, *graphs));
            all->setProperty ("graphs", juce::var (graphs.get()));
            return juce::JSON::toString (juce::var (all.get()), true);
        }

    private:
        struct Level
        {
            const NodeGraph* graph;
            const SubgraphNode* inside; // the Subgraph node it's the inside of; nullptr: the main graph
            std::unordered_set<const Node*> nodes;
            bool fromOutside; // something in it works from what comes in through that node
        };
        std::vector<Level> levels;

        /** Whether `sub` is the next step of the path: only part of it is needed. */
        bool isAround (size_t level, const SubgraphNode& sub) const
        {
            return level + 1 < levels.size() && levels[level + 1].inside == &sub;
        }

        void need (size_t level, const Node* n)
        {
            if (n == nullptr || ! levels[level].nodes.insert (n).second)
                return;
            needWhatFeeds (level, *n);
            if (auto* sub = dynamic_cast<const SubgraphNode*> (n); sub != nullptr && isAround (level, *sub))
                for (const auto& out : sub->getOutputNodes()) // it goes out and comes back in, through a Delay
                    need (level + 1, out.get());
        }

        void needWhatFeeds (size_t level, const Node& n)
        {
            for (const auto& in : n.inputs)
                if (! in->recorded && isWired (*in))
                    need (level, in->sourceNode.load());

            if (level > 0 && (dynamic_cast<const GraphInputNode*> (&n) != nullptr || readsAMacro (n)) && ! std::exchange (levels[level].fromOutside, true))
                needWhatFeeds (level - 1, *levels[level].inside);
        }

        static void forAllIn (const NodeGraph& graph, const std::function<void (const Node&)>& fn)
        {
            for (const auto& n : graph.getNodes())
            {
                fn (*n);
                if (auto* sub = dynamic_cast<const SubgraphNode*> (n.get()))
                    forAllIn (sub->getInnerGraph(), fn);
            }
        }

        juce::var contentOf (size_t level, juce::DynamicObject& graphs) const
        {
            const auto& l = levels[level];
            const auto wanted = [&] (const Node& n)
            {
                if (l.nodes.count (&n) > 0)
                    return true;
                if (auto* sub = dynamic_cast<const SubgraphNode*> (&n))
                    return isAround (level, *sub);
                return level > 0 && (dynamic_cast<const GraphInputNode*> (&n) != nullptr || dynamic_cast<const GraphOutputNode*> (&n) != nullptr); // its sockets stay as they are
            };
            return finish (serializePartToVar (*l.graph, wanted), *l.graph, level > 0, graphs, [&] (const SubgraphNode& sub)
            {
                return isAround (level, sub) ? "around-" + juce::String ((int) level + 1) : juce::String();
            });
        }

        /** Fills in what a graph's JSON needs to be opened by itself: the graphs
            its Subgraph nodes use, and which recordings its Samplers play. */
        static juce::var finish (juce::var content, const NodeGraph& graph, bool isSubgraph, juce::DynamicObject& graphs,
                                 const std::function<juce::String (const SubgraphNode&)>& idFor)
        {
            if (auto* nodes = content.getProperty ("nodes", {}).getArray())
                for (auto& v : *nodes)
                {
                    const auto* n = graph.findNode (v.getProperty ("id", {}).toString());
                    auto* properties = v.getProperty ("properties", {}).getDynamicObject();
                    if (n == nullptr || properties == nullptr)
                        continue;

                    if (auto* sub = dynamic_cast<const SubgraphNode*> (n))
                    {
                        const auto id = idFor (*sub);
                        properties->setProperty ("graph", id.isNotEmpty() ? id : addWhole (*sub, graphs));
                    }
                    if (auto* sampler = dynamic_cast<const SamplerNode*> (n); sampler != nullptr && sampler->isLinked())
                    {
                        properties->removeProperty ("beats");
                        properties->removeProperty ("take");
                        properties->setProperty ("recording", sampler->madeFrom);
                    }
                }

            if (auto* macros = content.getProperty ("macros", {}).getArray())
                for (int i = macros->size(); --i >= 0;)
                {
                    auto* o = (*macros)[i].getDynamicObject();
                    for (auto* key : { "color", "byhand" }) // nothing to do with how it sounds
                        o->removeProperty (key);
                    if (isSubgraph)
                    {
                        o->removeProperty ("value"); // its Subgraph node's knob
                        continue;
                    }
                    if (const auto* macro = graph.findMacro (o->getProperty ("id").toString()); macro != nullptr && o->getProperty ("targets").size() > 0)
                    {
                        o->setProperty ("value", (double) macro->getValueByHand());
                        o->removeProperty ("name");
                    }
                    else
                    {
                        macros->remove (i);
                    }
                }
            return content;
        }

        static juce::String addWhole (const SubgraphNode& sub, juce::DynamicObject& graphs)
        {
            // Nodes using the same saved graph share it, unless their
            // recordings may differ, as their knobs do.
            const auto& inner = sub.getInnerGraph();
            auto id = "whole-" + sub.getDefinitionId();
            bool records = false;
            forAllIn (inner, [&] (const Node& n)
            {
                auto* sampler = dynamic_cast<const SamplerNode*> (&n);
                records = records || (sampler != nullptr && sampler->isLinked());
            });
            if (records)
                id << "-" << graphs.getProperties().size();

            if (! graphs.hasProperty (id))
            {
                const auto makesSound = [] (const Node& n) { return dynamic_cast<const VisualizerNode*> (&n) == nullptr && dynamic_cast<const CommentNode*> (&n) == nullptr; };
                const auto content = finish (serializePartToVar (inner, makesSound), inner, true, graphs, [] (const SubgraphNode&) { return juce::String(); });
                graphs.setProperty (id, content);
            }
            return id;
        }
    };

    int channelOf (const Behind& behind)
    {
        int channel = 0;
        behind.forEach ([&] (const Node& n)
        {
            if (auto* midiIn = dynamic_cast<const MidiInNode*> (&n); midiIn != nullptr && channel == 0)
                channel = midiIn->channel.load();
        });
        return juce::jlimit (1, 16, channel);
    }

    /** Whatever feeds `sources` in their own graph, those included. */
    std::unordered_set<const Node*> whatFeeds (const std::vector<const Node*>& sources)
    {
        std::unordered_set<const Node*> found;
        std::vector<const Node*> toVisit (sources.begin(), sources.end());
        while (! toVisit.empty())
        {
            const auto* n = toVisit.back();
            toVisit.pop_back();
            if (n == nullptr || ! found.insert (n).second)
                continue;
            for (const auto& in : n->inputs)
                if (! in->recorded && isWired (*in))
                    toVisit.push_back (in->sourceNode.load());
        }
        return found;
    }

    /** The key that plays `sampler` as it is, and the MIDI channel to send it
        on: back through whatever plays the Sampler to the MIDI In at the
        start, which may transpose. */
    void findKey (const Project& project, GraphPath path, const SamplerNode& sampler, int& key, int& channel)
    {
        const auto* port = &sampler.midiInput;
        for (int i = 0; i < 64 && isWired (*port); ++i)
        {
            const auto* from = port->sourceNode.load();
            if (auto* midiIn = dynamic_cast<const MidiInNode*> (from))
            {
                key = juce::jlimit (0, 127, key - midiIn->transpose.load());
                if (midiIn->channel.load() > 0)
                    channel = midiIn->channel.load();
                return;
            }
            if (auto* arp = dynamic_cast<const ArpeggiatorNode*> (from))
            {
                port = &arp->midiInput;
                continue;
            }
            const auto* sub = dynamic_cast<const GraphInputNode*> (from) != nullptr ? project.resolveNode (path) : nullptr;
            if (sub == nullptr)
                return;
            const InputPort* outside = nullptr;
            for (int k = 0; k < sub->getNumSignalInputs(); ++k)
                if (sub->getInputKey (k).fromFirstOccurrenceOf (":", false, false) == from->id)
                    outside = sub->inputs[(size_t) k].get();
            if (outside == nullptr)
                return;
            port = outside;
            path.remove (path.size() - 1);
        }
    }

    /** The one that goes with this as the other side of a stereo pair, or -1.
        `isRight`: this is the right side. */
    template <typename Ports>
    int otherSide (const Ports& ports, int index, bool& isRight)
    {
        isRight = false;
        auto words = juce::StringArray::fromTokens (ports[(size_t) index]->name, " ", "");
        for (auto& word : words)
            for (const auto& [left, right] : { std::pair<const char*, const char*> { "Left", "Right" }, { "L", "R" } })
            {
                const bool wasRight = word.equalsIgnoreCase (right);
                if (! wasRight && ! word.equalsIgnoreCase (left))
                    continue;

                word = wasRight ? left : right;
                const auto wanted = words.joinIntoString (" ");
                for (size_t i = 0; i < ports.size(); ++i)
                    if (ports[i]->name.equalsIgnoreCase (wanted))
                    {
                        isRight = wasRight;
                        return (int) i;
                    }
                return -1;
            }
        return -1;
    }

    /** What plays the part of the patch behind these: a MIDI In, or a MIDI
        Graph Input, or nullptr if nothing does. */
    const Node* notesFor (const NodeGraph& graph, const std::vector<const Node*>& sources)
    {
        const Node* fromOutside = nullptr;
        const auto behind = whatFeeds (sources);
        for (const auto& n : graph.getNodes())
        {
            if (behind.count (n.get()) == 0)
                continue;
            if (dynamic_cast<const MidiInNode*> (n.get()) != nullptr)
                return n.get();
            if (auto* in = dynamic_cast<const GraphInputNode*> (n.get()); in != nullptr && in->isMidi() && fromOutside == nullptr)
                fromOutside = in;
        }
        return fromOutside;
    }

    bool hasMidiIn (const NodeGraph& graph)
    {
        return std::any_of (graph.getNodes().begin(), graph.getNodes().end(), [] (const auto& n)
        {
            auto* sub = dynamic_cast<const SubgraphNode*> (n.get());
            return dynamic_cast<const MidiInNode*> (n.get()) != nullptr || (sub != nullptr && hasMidiIn (sub->getInnerGraph()));
        });
    }

    bool hasChords (const NodeGraph& graph)
    {
        for (const auto& box : graph.voiceBoxes)
            if (box.voices > 1 && ! graph.nodesInVoiceBox (box).empty())
                return true;
        return std::any_of (graph.getNodes().begin(), graph.getNodes().end(), [] (const auto& n)
        {
            if (auto* osc = dynamic_cast<const OscillatorNode*> (n.get()))
                return osc->getPolyMode();
            if (auto* sampler = dynamic_cast<const SamplerNode*> (n.get()))
                return sampler->polyMode.load();
            auto* sub = dynamic_cast<const SubgraphNode*> (n.get());
            return sub != nullptr && ((sub->perNote.load() && sub->voices.load() > 1) || hasChords (sub->getInnerGraph()));
        });
    }

    /** Whether what's behind these can play more than one note at once. */
    bool playsChords (const NodeGraph& graph, const std::vector<const Node*>& sources)
    {
        const auto behind = whatFeeds (sources);
        for (const auto& box : graph.voiceBoxes)
            if (box.voices > 1)
                for (const auto* n : graph.nodesInVoiceBox (box))
                    if (behind.count (n) > 0)
                        return true;

        return std::any_of (behind.begin(), behind.end(), [] (const Node* n)
        {
            if (auto* osc = dynamic_cast<const OscillatorNode*> (n))
                return osc->getPolyMode();
            if (auto* sampler = dynamic_cast<const SamplerNode*> (n))
                return sampler->polyMode.load();
            auto* sub = dynamic_cast<const SubgraphNode*> (n);
            return sub != nullptr && ((sub->perNote.load() && sub->voices.load() > 1) || hasChords (sub->getInnerGraph()));
        });
    }
}

juce::String Recipe::id() const
{
    juce::MemoryOutputStream all;
    all << patch << "\n" << path.joinIntoString ("/") << "\n" << leftNode << "." << leftOutput << "\n" << rightNode << "." << rightOutput << "\n"
        << note << " " << channel << " " << beats << " " << bpm << " " << sampleRate << " " << take;
    return recordings::idFor (all.getData(), all.getDataSize());
}

Recipe describe (const Project& project, const GraphPath& path, const SamplerNode& sampler, double bpm, double sampleRate)
{
    Recipe r;
    r.note = sampler.rootNote.load();
    r.beats = sampler.recordBeats;
    r.bpm = std::round (juce::jlimit (10.0, 1000.0, bpm) * 1000.0) / 1000.0;
    r.sampleRate = sampleRate;

    const auto* left = isWired (sampler.recordLeft) ? &sampler.recordLeft : &sampler.recordRight;
    r.leftNode = left->sourceNode.load()->id;
    r.leftOutput = left->sourceOutputIndex.load();
    if (isWired (sampler.recordRight) && left != &sampler.recordRight)
    {
        r.rightNode = sampler.recordRight.sourceNode.load()->id;
        r.rightOutput = sampler.recordRight.sourceOutputIndex.load();
    }

    Behind behind (project, path);
    if (! behind.found)
        return r;
    behind.add (left->sourceNode.load());
    if (r.rightNode.isNotEmpty())
        behind.add (sampler.recordRight.sourceNode.load());

    r.goesRound = behind.contains (&sampler);
    r.channel = channelOf (behind);
    findKey (project, path, sampler, r.note, r.channel);
    behind.forEach ([&r] (const Node& n)
    {
        r.hearsInput = r.hearsInput || dynamic_cast<const AudioInputNode*> (&n) != nullptr;
        r.isRandom = r.isRandom || dynamic_cast<const RandomNode*> (&n) != nullptr;
        r.hearsNotes = r.hearsNotes || dynamic_cast<const MidiInNode*> (&n) != nullptr;
        if (auto* s = dynamic_cast<const SamplerNode*> (&n))
        {
            if (auto sample = s->getCurrentSample())
            {
                if (s->isLinked() && s->madeFrom.isNotEmpty())
                    recordings::lend (s->madeFrom, sample);
                r.uses.push_back (std::move (sample));
            }
            if (s->isLinked())
                r.madeFrom.push_back (s);
        }
    });
    r.take = r.isRandom ? sampler.recordTake : 0;
    if (! r.goesRound)
        r.patch = behind.asProject (r.path);
    return r;
}

std::shared_ptr<const Audio> play (const Recipe& r, const std::atomic<bool>* stop)
{
    auto loaded = Project::load (r.patch, {});
    if (! loaded.success)
        return nullptr;

    auto* graph = loaded.root.get();
    for (const auto& id : r.path)
    {
        auto* sub = dynamic_cast<SubgraphNode*> (graph->findNode (id));
        if (sub == nullptr)
            return nullptr;
        graph = &sub->getInnerGraph();
    }

    constexpr double longest = 60.0; // seconds
    const double seconds = juce::jmin (longest, r.beats * 60.0 / r.bpm);
    const int frames = juce::jmax (64, juce::roundToInt (seconds * r.sampleRate));
    const int after = juce::roundToInt (SamplerNode::loopJoinSeconds * r.sampleRate) + 4;

    // One cable is both sides of the recording: it can carry stereo.
    const bool oneCable = r.rightNode.isEmpty();
    auto tap = std::make_shared<RecordingTapNode> (graph->generateUniqueId ("recording"), 2, frames + after);
    graph->addNode (tap);
    if (! graph->connect (r.leftNode, r.leftOutput, tap->id, 0)
        || ! graph->connect (oneCable ? r.leftNode : r.rightNode, oneCable ? r.leftOutput : r.rightOutput, tap->id, 1))
        return nullptr;

    // The same noise every time, until another take is asked for.
    juce::int64 seed = 0x47616c6c69756dll + r.take;
    for (auto& n : loaded.root->collectRunnableNodes())
        if (auto* random = dynamic_cast<RandomNode*> (n.get()))
            random->useSeed (seed = juce::Random (seed).nextInt64() ^ n->id.hashCode64());

    constexpr int block = 512;
    GraphEngine engine (true);
    engine.prepare (r.sampleRate, block);
    engine.rebuild (*loaded.root);
    if (engine.getLastError().isNotEmpty())
        return nullptr;

    TransportState transport;
    transport.bpm = r.bpm;
    transport.isPlaying = true;

    const juce::ScopedNoDenormals noDenormals;
    juce::AudioBuffer<float> output (2, block);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (r.channel, r.note, (juce::uint8) 100), 0);
    for (int done = 0; done < frames + after; done += block)
    {
        if (stop != nullptr && stop->load())
            return nullptr;
        output.clear();
        transport.ppqPosition = done / r.sampleRate * r.bpm / 60.0;
        engine.process (output, nullptr, midi, transport);
        midi.clear();
    }

    if (const auto* sides = tap->recording.getArrayOfReadPointers();
        oneCable && std::equal (sides[0], sides[0] + tap->recording.getNumSamples(), sides[1]))
        tap->recording.setSize (1, tap->recording.getNumSamples(), true);

    auto sound = std::make_shared<Audio>();
    sound->recording = true;
    sound->sampleRate = r.sampleRate;
    sound->numChannels = tap->recording.getNumChannels();
    sound->numFrames = frames;
    sound->afterEnd = after;
    sound->buffer = std::move (tap->recording);
    return sound;
}

Sound soundFrom (const NodeGraph& graph, const Node& node, int outputIndex)
{
    Sound sound;
    bool isRight = false;
    const int other = otherSide (node.outputs, outputIndex, isRight);
    sound.left = &node;
    sound.leftOutput = isRight ? other : outputIndex;
    if (other >= 0)
    {
        sound.right = &node;
        sound.rightOutput = isRight ? outputIndex : other;
    }

    // Not what feeds it back into itself: an echo's loop is part of the sound.
    const auto behind = whatFeeds ({ &node });
    for (const auto& n : graph.getNodes())
        for (auto& in : n->inputs)
            if (! in->recorded && isWired (*in) && in->sourceNode.load() == &node && behind.count (n.get()) == 0
                && (in->sourceOutputIndex.load() == outputIndex || in->sourceOutputIndex.load() == other))
                sound.into.push_back (in.get());
    return sound;
}

Sound soundInto (Node& node, int inputIndex)
{
    bool isRight = false;
    const int other = otherSide (node.inputs, inputIndex, isRight);
    auto* left = node.inputs[(size_t) (isRight ? other : inputIndex)].get();
    auto* right = other < 0 ? nullptr : node.inputs[(size_t) (isRight ? inputIndex : other)].get();

    Sound sound;
    for (auto* in : { left, right })
        if (in != nullptr && isWired (*in))
        {
            const auto* source = in->sourceNode.load();
            const int output = in->sourceOutputIndex.load();
            if (sound.left == nullptr)
            {
                sound.left = source;
                sound.leftOutput = output;
            }
            else if (source != sound.left || output != sound.leftOutput)
            {
                sound.right = source;
                sound.rightOutput = output;
            }
            sound.into.push_back (in);
        }
    return sound;
}

bool isSound (const Sound& sound)
{
    const auto is = [] (const Node* n, int output)
    {
        return n != nullptr && juce::isPositiveAndBelow (output, (int) n->outputs.size()) && n->outputs[(size_t) output]->kind.load() != SignalKind::midi
            && dynamic_cast<const MidiInNode*> (n) == nullptr && dynamic_cast<const ArpeggiatorNode*> (n) == nullptr
            && dynamic_cast<const AudioToMidiNode*> (n) == nullptr && dynamic_cast<const ConstantNode*> (n) == nullptr;
    };
    return is (sound.left, sound.leftOutput) && (sound.right == nullptr || is (sound.right, sound.rightOutput));
}

bool isPlayedByKeys (const NodeGraph& graph, const Sound& sound)
{
    const auto behind = whatFeeds ({ sound.left, sound.right });
    return notesFor (graph, { sound.left, sound.right }) != nullptr
        || std::any_of (behind.begin(), behind.end(), [] (const Node* n)
           {
               auto* sub = dynamic_cast<const SubgraphNode*> (n);
               return sub != nullptr && hasMidiIn (sub->getInnerGraph());
           });
}

juce::String whyNot (const Project& project, const GraphPath& path, const Sound& sound)
{
    if (! isSound (sound))
        return "There's no sound here to record";

    Behind behind (project, path);
    behind.add (sound.left);
    behind.add (sound.right);
    bool hearsInput = false;
    behind.forEach ([&hearsInput] (const Node& n) { hearsInput = hearsInput || dynamic_cast<const AudioInputNode*> (&n) != nullptr; });
    return hearsInput ? "Gallium can't play the audio input again by itself" : juce::String();
}

SamplerNode& insertSampler (NodeGraph& graph, const Sound& sound, int key)
{
    std::vector<const Node*> sources { sound.left };
    if (sound.right != nullptr)
        sources.push_back (sound.right);

    auto& sampler = dynamic_cast<SamplerNode&> (graph.addNode (std::make_shared<SamplerNode> (graph.generateUniqueId ("sampler"))));
    sampler.loop = true;

    const auto* notes = notesFor (graph, sources);
    if (notes != nullptr)
    {
        graph.connect (notes->id, 0, sampler.id, 0);
        sampler.playOnlyWhileMidiHeld = true;
        sampler.retriggerOnMidi = true;
        sampler.polyMode = playsChords (graph, sources);

        // The last key played, if this MIDI In lets it through: what the
        // Sampler gets for it is what plays the recording as it is.
        int lowest = 0, highest = 127, transpose = 0;
        if (auto* midiIn = dynamic_cast<const MidiInNode*> (notes))
        {
            lowest = midiIn->lowNote.load();
            highest = juce::jmax (lowest, midiIn->highNote.load());
            transpose = midiIn->transpose.load();
        }
        constexpr int c2 = 48;
        sampler.rootNote = juce::jlimit (0, 127, juce::jlimit (lowest, highest, key >= 0 ? key : c2) + transpose);
    }
    else
    {
        // Nothing here plays it: it goes on by itself, and so does this. (A
        // MIDI In inside a subgraph can still make its key matter.)
        sampler.playOnLoad = true;
        if (key >= 0 && isPlayedByKeys (graph, sound))
            sampler.rootNote = juce::jmin (127, key);
    }

    const int left = (int) sampler.inputs.size() - 2;
    graph.connect (sound.left->id, sound.leftOutput, sampler.id, left);
    if (sound.right != nullptr)
        graph.connect (sound.right->id, sound.rightOutput, sampler.id, left + 1);

    placeAfter (graph, sampler, *sound.left, notes != nullptr);
    return sampler;
}

void playInstead (const Sound& sound, SamplerNode& sampler)
{
    // The audio thread may read it as soon as something's wired to it.
    sampler.prepare (sound.left->getSampleRate(), sound.left->getMaxBlockSize());
    for (auto* in : sound.into)
    {
        // One cable was both sides, so a socket that took both still does.
        const bool right = sound.right != nullptr ? in->sourceNode.load() == sound.right && in->sourceOutputIndex.load() == sound.rightOutput
                                                  : in->side == InputPort::Side::right;
        const bool both = sound.right == nullptr && in->side == InputPort::Side::both;
        in->sourceOutputIndex = both ? 2 : right ? 1 : 0;
        in->sourceNode = &sampler;
    }
}

SamplerNode* insertKept (const Project& project, NodeGraph& root, const Audio& audio, int key)
{
    recordings::Kept kept;
    const auto id = recordings::keep (audio, kept);
    if (id.isEmpty())
        return nullptr;

    const auto& nodes = root.getNodes();
    const auto isOutput = [] (const auto& n) { return dynamic_cast<AudioOutputNode*> (n.get()) != nullptr; };
    const auto output = std::find_if (nodes.begin(), nodes.end(), isOutput);
    const auto before = output != nodes.end() ? soundInto (**output, 0) : Sound {};
    const bool instead = before.left != nullptr && whyNot (project, {}, before).isEmpty();

    SamplerNode* sampler = nullptr;
    if (instead)
    {
        sampler = &insertSampler (root, before, key);
        for (int i = 0; i < (int) sampler->inputs.size(); ++i)
            if (sampler->inputs[(size_t) i]->recorded)
                root.disconnect (sampler->id, i); // it's a recording already
    }
    else
    {
        const auto out = output != nodes.end() ? *output : nullptr;
        sampler = dynamic_cast<SamplerNode*> (&root.addNode (std::make_shared<SamplerNode> (root.generateUniqueId ("sampler"))));
        sampler->rootNote = juce::jlimit (0, 127, key);
        const auto notes = std::find_if (nodes.begin(), nodes.end(), [] (const auto& n) { return dynamic_cast<MidiInNode*> (n.get()) != nullptr; });
        if (notes != nodes.end())
            root.connect ((*notes)->id, 0, sampler->id, 0);
        sampler->playOnlyWhileMidiHeld = sampler->retriggerOnMidi = true;
        if (before.left != nullptr)
        {
            placeUnder (root, *sampler, out->editorPosition.x);
        }
        else if (out != nullptr)
        {
            // Nothing went out just now: it goes in front of Audio Out.
            sampler->editorPosition = out->editorPosition - juce::Point<float> (300.0f, 0.0f);
            sampler->prepare (out->getSampleRate(), out->getMaxBlockSize());
            root.connect (sampler->id, 0, out->id, 0);
            root.connect (sampler->id, 1, out->id, 1);
        }
    }

    // Played by a key, it's what it was, once. By none, it goes on as that did.
    const bool byKey = sampler->midiInput.mode.load() == InputSourceMode::connection;
    sampler->loop = sampler->playOnLoad = ! byKey && instead;
    sampler->setRecording (recordings::find (id), id);
    if (instead)
        playInstead (before, *sampler);
    return sampler;
}

std::vector<Linked> findLinked (const NodeGraph& root)
{
    std::vector<Linked> found;
    const std::function<void (const NodeGraph&, const GraphPath&)> lookIn = [&] (const NodeGraph& graph, const GraphPath& path)
    {
        for (const auto& n : graph.getNodes())
        {
            if (auto* sampler = dynamic_cast<SamplerNode*> (n.get()); sampler != nullptr && (sampler->isLinked() || sampler->madeFrom.isNotEmpty()))
                found.push_back ({ path, sampler });
            if (auto* sub = dynamic_cast<SubgraphNode*> (n.get()))
            {
                auto inside = path;
                inside.add (sub->id);
                lookIn (sub->getInnerGraph(), inside);
            }
        }
    };
    lookIn (root, {});
    return found;
}

} // namespace gallium::resample
