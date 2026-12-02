#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Graph/GraphState.h"
#include "Graph/DefaultPatch.h"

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
}

void GalliumAudioProcessor::buildDefaultPatch()
{
    // See Graph/DefaultPatch.h's own comment for why this is a shared
    // function rather than logic living here directly -- the editor's
    // own "New" button (GraphEditorPanel) needs to build exactly this
    // same starting point, and this guarantees the two can never drift
    // apart from each other.
    defaultAudioOutput = gallium::resetGraphToDefaultPatch (graph);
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
    engine.rebuild (graph);

    // Pre-sized here so processBlock()'s setSize() call on inputCopy never
    // needs to reallocate on the audio thread in the steady state -- hosts
    // may call processBlock with anywhere up to this many samples.
    inputCopy.setSize (2, samplesPerBlock, false, false, true);
}

void GalliumAudioProcessor::reset()
{
    engine.reset();
}

void GalliumAudioProcessor::notifyGraphChanged()
{
    engine.rebuild (graph);
}

void GalliumAudioProcessor::updateTransport()
{
    if (auto* playHead = getPlayHead())
    {
        if (const auto position = playHead->getPosition())
        {
            if (auto bpm = position->getBpm())
                transport.bpm = *bpm;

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

    engine.process (buffer, inputPtr, midiMessages, transport);
}

juce::AudioProcessorEditor* GalliumAudioProcessor::createEditor()
{
    return new GalliumAudioProcessorEditor (*this);
}

void GalliumAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // The whole project -- root graph plus every graph its subgraphs use --
    // as one self-contained bundle (see Graph/Project.h), so a DAW session
    // never depends on any file outside itself.
    const juce::String json = project.toHostStateText();
    juce::MemoryOutputStream stream (destData, true);
    stream.writeString (json);
}

void GalliumAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    juce::MemoryInputStream stream (data, (size_t) sizeInBytes, false);
    const juce::String json = stream.readString();

    // Accepts both the project bundle and a plain graph saved by a version
    // of Gallium from before subgraphs existed.
    auto parsed = gallium::Project::load (json, juce::File());
    if (! parsed.success)
        return; // corrupt or foreign state -- leave the current graph untouched rather than half-apply it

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
    graph.voiceBoxes = parsed.root->voiceBoxes; // EXPERIMENT
    project.adopt (parsed);

    // Fixes up hostSlot for any macro whose own saved slot (see
    // Graph/GraphState.cpp) was missing, out of range, or collided with
    // another macro's -- shouldn't happen from a state blob this
    // processor itself wrote, but a hand-edited or foreign one is
    // possible -- and republishes the pool's own slot map to match
    // (which also fully repopulates everything clearAllSlots() above
    // just cleared, for every macro that still has a valid slot).
    macroParameterPool.reconcileSlots (graph);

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

    // If the editor happens to already be open (loading a different
    // preset into a running instance, not the more common "restored
    // before the UI was ever shown" case), bring its canvas/macro toolbar
    // in sync with the graph that was just swapped in underneath it --
    // see GalliumAudioProcessorEditor::refreshFromGraph()'s own comment.
    if (auto* editor = dynamic_cast<GalliumAudioProcessorEditor*> (getActiveEditor()))
        editor->refreshFromGraph();
}

// This creates new instances of the plugin.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GalliumAudioProcessor();
}
