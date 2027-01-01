#include "PluginProcessor.h"
#include "Graph/Latency.h"
#include "Graph/TailLength.h"
#include "PluginEditor.h"
#include "Graph/GraphState.h"
#include "Graph/DefaultPatch.h"
#include "Graph/GraphText.h"
#include "Graph/Sounds.h"
#include "Editor/StartingPatch.h"
#include "Graph/CanvasGeometry.h"
#include "Nodes/AudioOutputNode.h"
#include "Nodes/MidiInNode.h"
#include "Nodes/SubgraphNode.h"

#include <algorithm>
#include <functional>
#include <utility>

namespace
{
    // Declares GalliumAudioProcessor's fixed pool of host-automatable
    // macro parameters and hands ownership of each to `processor` via
    // addParameter() -- the standard JUCE "raw parameter" pattern, same
    // ownership model as any other AudioProcessorParameter. Has to run
    // as a free function taking `processor` by reference, called from
    // GalliumAudioProcessor's own member-initializer list (see the
    // constructor below), rather than being assembled in the constructor
    // body: MacroParameterPool has no default constructor to
    // default-construct the member with first and fill in later --
    // deliberately so, since a MacroParameterPool with no parameters
    // behind it isn't a meaningful, half-valid state worth being able to
    // construct at all -- so the array has to be fully built before
    // macroParameterPool's own constructor runs, not after.
    //
    // Plain, generic names ("Macro 1".."Macro N") rather than anything
    // describing what each one currently does: which InputPort, if any,
    // a given macro drives can change at any time as the user rewires the
    // patch, same reasoning as why a fixed pool exists here at all rather
    // than one host parameter per InputPort -- see MacroParameterPool.h's
    // own comment.
    std::array<juce::AudioParameterFloat*, (size_t) gallium::Macro::maxMacroSlots>
        createMacroParameters (juce::AudioProcessor& processor)
    {
        std::array<juce::AudioParameterFloat*, (size_t) gallium::Macro::maxMacroSlots> params {};

        for (int i = 0; i < gallium::Macro::maxMacroSlots; ++i)
        {
            auto* p = new juce::AudioParameterFloat (
                juce::ParameterID ("macro" + juce::String (i + 1), 1),
                "Macro " + juce::String (i + 1),
                0.0f, 1.0f, 0.0f);

            processor.addParameter (p); // processor now owns *p
            params[(size_t) i] = p;
        }

        return params;
    }
}

GalliumAudioProcessor::GalliumAudioProcessor()
    : AudioProcessor (BusesProperties()
                           .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                           .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      macroParameterPool (createMacroParameters (*this))
{
    buildDefaultPatch();
    updateTailLength();
    startTimerHz (2);
}

void GalliumAudioProcessor::buildDefaultPatch()
{
    // Whatever Settings > Editing says new patches start with -- the same
    // function the editor's New uses (Editor/StartingPatch.h), so the two
    // never differ. A project's own patch replaces this as soon as the
    // host restores it (setStateInformation()).
    juce::String problem;
    if (auto loaded = gallium::editor::buildStartingPatch (graph, problem))
        adoptLoadedProject (*loaded);

    defaultAudioOutput = nullptr;
    for (auto& node : graph.getNodes())
        if (auto* out = dynamic_cast<gallium::AudioOutputNode*> (node.get()))
            defaultAudioOutput = out;
}

bool GalliumAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    // The input bus is optional: some hosts won't offer a sidechain-style
    // input on an instrument track at all, so accept it being disabled too
    // rather than refusing to load in that case.
    const auto in = layouts.getMainInputChannelSet();
    return in == juce::AudioChannelSet::disabled()
        || in == juce::AudioChannelSet::mono()
        || in == juce::AudioChannelSet::stereo();
}

void GalliumAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    liveRecordings.setSampleRate (sampleRate);
    liveRecordings.makeNow();
    engine.rebuild (graph);
    takePlayer.stop(); // at another rate it would be out of tune
    heard.prepare (sampleRate);
    updateTailLength();
    updateLatency();

    // Pre-sized here so processBlock()'s setSize() call on inputCopy never
    // needs to reallocate on the audio thread in the steady state -- hosts
    // may call processBlock with anywhere up to this many samples.
    inputCopy.setSize (2, samplesPerBlock, false, false, true);
    playedByHand.ensureSize (4096);
    loadMeasurer.reset (sampleRate, samplesPerBlock);
}

void GalliumAudioProcessor::reset()
{
    engine.reset();
}

void GalliumAudioProcessor::updateTailLength()
{
    tailSeconds.store (gallium::estimateTailSeconds (graph), std::memory_order_relaxed);
}

void GalliumAudioProcessor::updateLatency()
{
    // Tells the host if it's changed.
    setLatencySamples (juce::roundToInt (gallium::latencyOf (graph) * 0.001 * getSampleRate()));
}

void GalliumAudioProcessor::timerCallback()
{
    const std::unique_lock<std::recursive_mutex> guard (project.beingReplaced(), std::try_to_lock);
    if (! guard.owns_lock())
        return;
    updateTailLength();
    updateLatency(); // an effect can be turned off
}

void GalliumAudioProcessor::notifyGraphChanged()
{
    engine.rebuild (graph);
    updateTailLength();
    updateLatency();
    liveRecordings.lookSoon();
}

void GalliumAudioProcessor::updateTransport()
{
    if (auto* playHead = getPlayHead())
    {
        if (const auto position = playHead->getPosition())
        {
            if (auto bpm = position->getBpm())
            {
                transport.bpm = *bpm;
                liveRecordings.setTempo (*bpm);
            }

            if (auto ppq = position->getPpqPosition())
                transport.ppqPosition = *ppq;

            if (auto sig = position->getTimeSignature())
            {
                transport.timeSigNumerator = sig->numerator;
                transport.timeSigDenominator = sig->denominator;
            }

            transport.isPlaying = position->getIsPlaying();
            transport.isRecording = position->getIsRecording();
            transport.isLooping = position->getIsLooping();
            return;
        }
    }

    transport.isPlaying = false;
}

void GalliumAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const juce::AudioProcessLoadMeasurer::ScopedTimer loadTimer (loadMeasurer, buffer.getNumSamples());
    updateTransport();

    // Refreshes every macro's own Macro::value from whichever host
    // parameter owns its slot, before engine.process() (below) runs any
    // node against this block -- see MacroParameterPool::syncFromHost()'s
    // own comment for why this is a plain, unconditional read rather than
    // anything that needs to reconcile against a UI-driven write.
    macroParameterPool.syncFromHost();

    juce::AudioBuffer<float>* inputPtr = nullptr;

    if (auto* bus = getBus (true, 0))
    {
        if (bus->isEnabled())
        {
            // A genuine copy, not an aliasing view into `buffer` -- as an
            // Effect, `buffer` also IS the main output bus (same channel
            // count, same in-place-processing convention every insert
            // effect relies on), and AudioOutputNode overwrites it wholesale
            // (see its own process()). Copying means AudioInputNode always
            // sees the host's original audio regardless of what order the
            // graph happens to process nodes in, rather than depending on
            // AudioOutputNode never running before it -- which the graph's
            // topological sort only actually guarantees when the two are
            // connected to each other. setSize()'s avoidReallocating flag
            // never reallocates here in the steady state, since inputCopy
            // is already pre-sized in prepareToPlay().
            const auto hostInputView = getBusBuffer (buffer, true, 0);
            const int numCh = hostInputView.getNumChannels();
            const int numSamples = hostInputView.getNumSamples();

            inputCopy.setSize (juce::jmax (1, numCh), numSamples, false, false, true);
            for (int ch = 0; ch < numCh; ++ch)
                inputCopy.copyFrom (ch, 0, hostInputView, ch, 0, numSamples);

            inputPtr = &inputCopy;
        }
    }

    playedByHand.clear();
    engine.process (buffer, inputPtr, midiMessages, transport, isNonRealtime() ? nullptr : &playedByHand);

    for (const juce::MidiBuffer* notes : { &midiMessages, &playedByHand })
        for (const auto event : *notes)
            if (event.numBytes == 3 && (event.data[0] & 0xf0) == 0x90 && event.data[2] > 0)
                lastNotePlayed.store (event.data[1], std::memory_order_relaxed);

    // The meter's peaks: kept at the loudest since the editor last took them.
    for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
    {
        const float peak = buffer.getMagnitude (ch, 0, buffer.getNumSamples());
        auto& slot = outputPeaks[(size_t) ch];
        float previous = slot.load (std::memory_order_relaxed);
        while (peak > previous && ! slot.compare_exchange_weak (previous, peak, std::memory_order_relaxed)) {}
    }

    // No sound is 40 dB over full scale: a feedback loop has run away. It
    // would stay there, so it's silenced and starts again from nothing.
    constexpr float runaway = 100.0f;
    if (buffer.getMagnitude (0, buffer.getNumSamples()) > runaway)
    {
        buffer.clear();
        engine.restartLoops();
        runaways.fetch_add (1, std::memory_order_relaxed);
    }

    // What you hear, that is: not a render faster than that.
    if (! isNonRealtime())
    {
        heard.write (buffer, midiMessages, playedByHand);
        takePlayer.addTo (buffer);
    }
}

void GalliumAudioProcessor::releaseKeysPressedByHand()
{
    const std::function<void (gallium::NodeGraph&)> releaseIn = [&releaseIn] (gallium::NodeGraph& g)
    {
        for (auto& n : g.getNodes())
            if (auto* midiIn = dynamic_cast<gallium::MidiInNode*> (n.get()))
                midiIn->releaseAll();
            else if (auto* sub = dynamic_cast<gallium::SubgraphNode*> (n.get()))
                releaseIn (sub->getInnerGraph());
    };
    releaseIn (graph);
}

void GalliumAudioProcessor::lookForUpdates()
{
    if (! updateChecker.has_value())
        updateChecker.emplace();
    (*updateChecker)->windowOpened();
}

juce::AudioProcessorEditor* GalliumAudioProcessor::createEditor()
{
    return new GalliumAudioProcessorEditor (*this);
}

void GalliumAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // Macros normally pick up their host parameter's value at the start of
    // each audio block. A host can move a parameter and save straight away
    // (with the transport stopped, or pluginval's state test) -- take the
    // parameters' current values first, so what's saved is what the host
    // shows. Only atomics are touched, so any thread may call this.
    macroParameterPool.syncFromHost();
    const std::lock_guard<std::recursive_mutex> notNow (project.beingReplaced());

    // A patch from the host this Gallium couldn't open (made with a newer
    // version, say) goes back exactly as it came, unless the user has since
    // replaced it with a patch of their own.
    {
        const juce::ScopedLock sl (unopenedLock);
        if (unopenedState.isNotEmpty())
        {
            if (project.toUndoSnapshotText() == projectWhileUnopened)
            {
                juce::MemoryOutputStream keep (destData, true);
                keep.writeString (unopenedState);
                return;
            }

            unopenedState.clear();
            unopenedReason.clear();
            projectWhileUnopened.clear();
        }
    }

    // Every host parameter's value, macro or not: a host expects all of a
    // plugin's parameters back after restoring its state, including the
    // slots no macro owns yet (see setStateInformation()).
    juce::Array<juce::var> values;
    for (int slot = 0; slot < gallium::Macro::maxMacroSlots; ++slot)
        if (auto* p = macroParameterPool.getParameter (slot))
            values.add (p->get());

    juce::NamedValueSet extras;
    extras.set ("hostParameters", values);
    if (! gallium::resample::findLinked (graph).empty()) // what they were made at, for when the project's opened again
        extras.set ("tempo", liveRecordings.getTempo());

    // With them, the whole project -- root graph plus every graph its
    // subgraphs use -- as one self-contained bundle (see Graph/Project.h) with
    // the sounds it plays (Graph/Sounds.h), so a DAW session never depends on
    // any file outside itself.
    juce::MemoryOutputStream stream (destData, true);
    project.writeHostState (stream, extras);
    stream.writeByte (0);
}

void GalliumAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    // Text that ends with a 0. Its sounds first, which leaves it short enough to read twice.
    const auto* const text = static_cast<const char*> (data);
    const auto length = (size_t) (std::find (text, text + juce::jmax (0, sizeInBytes), '\0') - text);
    std::vector<gallium::sounds::Held> sounds;
    const auto json = gallium::sounds::takeFrom (text, length, sounds);
    const auto state = juce::JSON::parse (json);
    const std::lock_guard<std::recursive_mutex> replacing (project.beingReplaced());

    // The host says its tempo only once it plays.
    if (const double tempo = state.getProperty ("tempo", 0.0); tempo > 0.0)
        liveRecordings.setTempo (tempo);

    juce::String error;
    if (! loadProjectText (json, &error))
    {
        keepUnopenedState (juce::String::fromUTF8 (text, (int) length), error);
        return;
    }

    // Every host parameter gets back the value it was saved with
    // (getStateInformation()), whether or not a macro owns it -- including a
    // slot only assigned to a macro since. A macro's own value was taken from
    // its parameter when saving, so for an owned slot these agree, and the
    // macro follows its parameter from the next block either way.
    const auto saved = state.getProperty ("hostParameters", {});   // kept alive: `values` points into it
    if (auto* values = saved.getArray())
        for (int slot = 0; slot < juce::jmin (values->size(), gallium::Macro::maxMacroSlots); ++slot)
            if (auto* p = macroParameterPool.getParameter (slot))
                p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, (float) (*values)[slot]));

    // A different patch: nothing from the old one to undo back to.
    undoHistory.reset (project.toUndoSnapshotText());

    // If the editor happens to already be open (loading a different
    // preset into a running instance, not the more common "restored
    // before the UI was ever shown" case), bring its canvas/macro toolbar
    // in sync with the graph that was just swapped in underneath it --
    // see GalliumAudioProcessorEditor::refreshFromGraph()'s own comment.
    if (auto* editor = dynamic_cast<GalliumAudioProcessorEditor*> (getActiveEditor()))
        editor->refreshFromGraph();
}

void GalliumAudioProcessor::keepUnopenedState (const juce::String& json, const juce::String& error)
{
    // The host restored a patch this Gallium can't open: most likely one
    // saved by a newer version (Project::load() refuses those rather than
    // half-load them), or a damaged one. Playing the starter patch in its
    // place would put the wrong sound in the user's song, and saving that
    // would overwrite their real patch in the project. So: silence -- just
    // an Audio Out -- and the patch kept as it came, saved back unchanged
    // (getStateInformation()) until the user replaces it with their own.
    macroParameterPool.clearAllSlots();
    graph.clear();
    auto out = std::make_shared<gallium::AudioOutputNode> ("out-1");
    out->editorPosition = { gallium::canvasWorldCenter + 850.0f, gallium::canvasWorldCenter + 120.0f };
    defaultAudioOutput = out.get();
    graph.addNode (out);
    project.clearForNew();
    macroParameterPool.reconcileSlots (graph);
    notifyGraphChanged();

    const auto snapshot = project.toUndoSnapshotText();
    undoHistory.reset (snapshot);

    {
        const juce::ScopedLock sl (unopenedLock);
        unopenedState = json;
        unopenedReason = error.isNotEmpty() ? error : juce::String ("It couldn't be read.");
        projectWhileUnopened = snapshot;
    }

    if (auto* editor = dynamic_cast<GalliumAudioProcessorEditor*> (getActiveEditor()))
        editor->refreshFromGraph();
}

juce::String GalliumAudioProcessor::getUnopenedStateReason() const
{
    const juce::ScopedLock sl (unopenedLock);
    if (unopenedState.isEmpty() || project.toUndoSnapshotText() != projectWhileUnopened)
        return {};
    return unopenedReason;
}

bool GalliumAudioProcessor::loadProjectText (const juce::String& json, juce::String* error)
{
    // Accepts both the project bundle and a plain graph saved by a version
    // of Gallium from before subgraphs existed.
    auto parsed = gallium::Project::load (json, juce::File());
    if (! parsed.success)
    {
        if (error != nullptr)
            *error = parsed.error;
        return false; // corrupt, foreign or newer state -- leave the current graph untouched rather than half-apply it
    }

    adoptLoadedProject (parsed);
    return true;
}

void GalliumAudioProcessor::adoptLoadedProject (gallium::Project::LoadResult& parsed)
{
    {
        const juce::ScopedLock sl (unopenedLock);
        unopenedState.clear();
        unopenedReason.clear();
        projectWhileUnopened.clear();
    }

    // Before graph.clear() below destroys the current macros: clears
    // every slot in the pool first, so the audio thread's own
    // syncFromHost() (running independently, on its own thread, and
    // therefore able to interleave at any point relative to this) can
    // never dereference one of them after they're gone -- see
    // MacroParameterPool::clearAllSlots()'s own comment.
    macroParameterPool.clearAllSlots();

    graph.clear();
    for (auto& n : parsed.root->getNodes())
        graph.addNode (n);
    for (auto& m : parsed.root->getMacros())
        graph.addMacro (m);
    graph.voiceBoxes = parsed.root->voiceBoxes;
    graph.latency = parsed.root->latency;
    project.adopt (parsed);

    // Fixes up hostSlot for any macro whose own saved slot (see
    // Graph/GraphState.cpp) was missing, out of range, or collided with
    // another macro's -- shouldn't happen from a state blob this
    // processor itself wrote, but a hand-edited or foreign one is
    // possible -- and republishes the pool's own slot map to match
    // (which also fully repopulates everything clearAllSlots() above
    // just cleared, for every macro that still has a valid slot).
    macroParameterPool.reconcileSlots (graph);

    liveRecordings.makeNow(); // before anything plays

    // Safe to call unconditionally here, before prepareToPlay() has ever
    // run or not -- rebuild() only needs the graph's own structure, not
    // sample rate/block size, and prepareToPlay() itself already calls it
    // unconditionally on the same object. Covers both the common case
    // (state restored during project load, before prepareToPlay() first
    // runs -- prepareToPlay()'s own rebuild() would have picked this up
    // regardless) and loading a different preset into an already-running
    // instance, where this is the only thing that makes the audio engine
    // pick up the change at all.
    notifyGraphChanged();
}

bool GalliumAudioProcessor::restoreUndoSnapshot (const juce::String& currentSnapshot, const juce::String& snapshot)
{
    if (applyInPlace (juce::JSON::parse (currentSnapshot), juce::JSON::parse (snapshot)))
    {
        notifyGraphChanged();
        return true;
    }

    return loadProjectText (snapshot);
}

namespace
{
    juce::String varText (const juce::var& v) { return juce::JSON::toString (v, true); }

    /** `graph` with `drop` keys removed from it, as text -- to compare the rest. */
    juce::String withoutKeys (const juce::var& graph, std::initializer_list<const char*> drop)
    {
        juce::DynamicObject::Ptr copy = new juce::DynamicObject();
        if (auto* obj = graph.getDynamicObject())
            for (auto& p : obj->getProperties())
                if (std::none_of (drop.begin(), drop.end(), [&p] (const char* k) { return p.name.toString() == k; }))
                    copy->setProperty (p.name, p.value);
        return varText (juce::var (copy.get()));
    }
}

bool GalliumAudioProcessor::applyInPlace (const juce::var& from, const juce::var& to)
{
    // Only when nothing but node settings, node positions/sizes and macro
    // values changed: same nodes (same ids and types, same order), same
    // cables, same macros and links, same subgraph library. Otherwise the
    // caller reloads the project.
    const auto rootFrom = from.getProperty ("root", juce::var());
    const auto rootTo = to.getProperty ("root", juce::var());
    if (! rootFrom.isObject() || ! rootTo.isObject())
        return false;

    if (withoutKeys (from, { "root" }) != withoutKeys (to, { "root" })
        || withoutKeys (rootFrom, { "nodes", "macros" }) != withoutKeys (rootTo, { "nodes", "macros" }))
        return false;

    // Macros: only their values may differ.
    const auto macrosFrom = rootFrom.getProperty ("macros", juce::var());
    const auto macrosTo = rootTo.getProperty ("macros", juce::var());
    const int numMacros = macrosTo.isArray() ? macrosTo.size() : 0;
    if ((macrosFrom.isArray() ? macrosFrom.size() : 0) != numMacros)
        return false;
    for (int i = 0; i < numMacros; ++i)
    {
        if (withoutKeys (macrosFrom[i], { "value", "byhand" }) != withoutKeys (macrosTo[i], { "value", "byhand" })
            || graph.findMacro (macrosTo[i].getProperty ("id", juce::var()).toString()) == nullptr)
            return false;
    }

    // Nodes: work out every change before making any.
    const auto* nodesFrom = rootFrom.getProperty ("nodes", juce::var()).getArray();
    const auto* nodesTo = rootTo.getProperty ("nodes", juce::var()).getArray();
    if (nodesFrom == nullptr || nodesTo == nullptr || nodesFrom->size() != nodesTo->size())
        return false;

    struct Change { gallium::Node* node; juce::var target; juce::DynamicObject::Ptr props; };
    std::vector<Change> changes;

    for (int i = 0; i < nodesTo->size(); ++i)
    {
        const auto& a = nodesFrom->getReference (i);
        const auto& b = nodesTo->getReference (i);
        if (withoutKeys (a, { "x", "y", "editorwidth", "editorheight", "properties" })
            != withoutKeys (b, { "x", "y", "editorwidth", "editorheight", "properties" }))
            return false;

        auto* node = graph.findNode (b.getProperty ("id", juce::var()).toString());
        if (node == nullptr)
            return false;

        // Only the settings that changed are applied, so nothing else is
        // touched (a Sampler doesn't reload its sample, say). A setting
        // that's gone, rather than changed, needs the full reload.
        juce::DynamicObject::Ptr props = new juce::DynamicObject();
        const auto pa = a.getProperty ("properties", juce::var());
        const auto pb = gallium::withThoseBackToNormal (b.getProperty ("properties", juce::var()), pa);
        if (auto* objA = pa.getDynamicObject())
            for (auto& p : objA->getProperties())
                if (! pb.hasProperty (p.name))
                    return false;
        if (auto* objB = pb.getDynamicObject())
            for (auto& p : objB->getProperties())
                if (! pa.hasProperty (p.name) || varText (pa[p.name]) != varText (p.value))
                    props->setProperty (p.name, p.value);

        changes.push_back ({ node, b, props });
    }

    for (auto& c : changes)
    {
        if (! c.props->getProperties().isEmpty())
        {
            juce::String error;
            if (! gallium::applyNodeProperties (*c.node, juce::var (c.props.get()), error))
                return false; // the caller's full reload puts everything right
        }

        c.node->editorPosition = { (float) (double) c.target.getProperty ("x", 0.0), (float) (double) c.target.getProperty ("y", 0.0) };
        c.node->editorWidth = (float) (double) c.target.getProperty ("editorwidth", 0.0);
        c.node->editorHeight = (float) (double) c.target.getProperty ("editorheight", 0.0);
    }

    for (int i = 0; i < numMacros; ++i)
    {
        auto* macro = graph.findMacro (macrosTo[i].getProperty ("id", juce::var()).toString());
        const float value = (float) (double) macrosTo[i].getProperty ("value", 0.0);
        macro->byHand = (float) (double) macrosTo[i].getProperty ("byhand", value);
        if (macro->value.load() == value)
            continue;
        macro->value = value;
        if (macro->hostSlot >= 0)
            macroParameterPool.setValueFromUI (macro->hostSlot, value); // tells the host too
    }

    return true;
}

// This creates new instances of the plugin.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GalliumAudioProcessor();
}
