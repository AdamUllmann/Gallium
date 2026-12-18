/*
    gallium-render: plays a Gallium patch offline, faster than real time, with
    no window and no DAW, and writes what it hears to a WAV file.

    It runs the real plugin processor (GalliumAudioProcessor), so a patch
    sounds exactly as it does in a DAW. Uses: listening to a patch without
    opening a host, batch-rendering, and the audio regression tests in
    tests/audio, which compare its --fingerprint output against stored
    references.

        gallium-render PATCH.json [-o OUT.wav] [--midi IN.mid] [--input IN.wav]
                       [--seconds S] [--tail S] [--bpm B] [--sample-rate R]
                       [--block N] [--float] [--seed N] [--fingerprint OUT.json] [--check]
                       [--roundtrip]

    This is a developer tool: its options and the fingerprint format may
    change as Gallium does (the fingerprint carries a version number).
*/
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "Graph/Project.h"
#include "Graph/NodeGraph.h"
#include "Nodes/RandomNode.h"

#include <cmath>
#include <iostream>

namespace
{
constexpr int fingerprintVersion = 2;   // bump when the layout or the measurement changes

void printUsage()
{
    std::cout <<
R"(gallium-render: play a Gallium patch offline and write the result to a WAV file.

Usage:
  gallium-render PATCH.json [options]

Options:
  -o, --out FILE.wav       Where to write the audio (24-bit; see --float).
  --midi FILE.mid          A standard MIDI file to play (all tracks, all channels).
  --input FILE.wav         Audio fed to Gallium's input (for effect patches).
  --seconds S              Length to render. Default: the MIDI or input's
                           length plus --tail, or 5 s if there is neither.
  --tail S                 Extra time after the MIDI/input ends (default 2).
  --bpm B                  The host tempo the patch sees. Default: the MIDI
                           file's first tempo, else 120. The transport plays
                           from the start, so tempo-synced nodes run.
  --sample-rate R          Default 48000.
  --block N                Samples per processing block (default 512).
  --float                  Write 32-bit float instead of 24-bit.
  --seed N                 Make every Random node's noise the same on every run
                           (by default it differs each time, as in the plugin).
                           The tests use this, so renders can be compared.
  --fingerprint FILE.json  Write a compact description of the sound (loudness
                           and spectrum every 50 ms): what tests/audio
                           compares. Doesn't need -o.
  --check                  Only load the patch and report; render nothing.
  --roundtrip              Check that saving and reopening changes nothing, the
                           way a DAW does it: load the patch, move every macro
                           (as automation would), play, save the plugin state,
                           load it into a fresh instance and play the same
                           input again. The two renders must match exactly;
                           -o and --fingerprint get the reopened one. Use with
                           --seed if the patch has Random nodes.
  -q, --quiet              Print nothing but errors.
  -h, --help               This text.

Exit status: 0 success, 1 bad arguments, 2 the patch or a file couldn't be
loaded, 3 the output contains NaN or infinity, 4 --roundtrip found a
difference.
)";
}

struct Args
{
    juce::File patch, out, midi, input, fingerprint;
    double seconds = -1.0, tail = 2.0, bpm = -1.0;
    juce::int64 seed = 0; bool fixedSeed = false;
    int sampleRate = 48000, block = 512;
    bool asFloat = false, checkOnly = false, quiet = false, roundtrip = false;
};

bool parseArgs (const juce::StringArray& a, Args& args)
{
    auto cwd = juce::File::getCurrentWorkingDirectory();
    auto file = [&] (const juce::String& s) { return cwd.getChildFile (s); };
    for (int i = 0; i < a.size(); ++i)
    {
        const auto& k = a[i];
        auto value = [&]() -> juce::String
        {
            if (i + 1 >= a.size()) { std::cerr << k << " needs a value\n"; return {}; }
            return a[++i];
        };
        if (k == "-h" || k == "--help")            { printUsage(); std::exit (0); }
        else if (k == "-o" || k == "--out")        args.out = file (value());
        else if (k == "--midi")                    args.midi = file (value());
        else if (k == "--input")                   args.input = file (value());
        else if (k == "--fingerprint")             args.fingerprint = file (value());
        else if (k == "--seconds")                 args.seconds = value().getDoubleValue();
        else if (k == "--tail")                    args.tail = value().getDoubleValue();
        else if (k == "--bpm")                     args.bpm = value().getDoubleValue();
        else if (k == "--sample-rate")             args.sampleRate = value().getIntValue();
        else if (k == "--block")                   args.block = value().getIntValue();
        else if (k == "--float")                   args.asFloat = true;
        else if (k == "--seed")                    { args.seed = value().getLargeIntValue(); args.fixedSeed = true; }
        else if (k == "--check")                   args.checkOnly = true;
        else if (k == "--roundtrip")               args.roundtrip = true;
        else if (k == "-q" || k == "--quiet")      args.quiet = true;
        else if (k.startsWith ("-"))               { std::cerr << "Unknown option " << k << " (see --help)\n"; return false; }
        else if (args.patch == juce::File())       args.patch = file (k);
        else                                       { std::cerr << "Unexpected argument " << k << "\n"; return false; }
    }
    if (args.patch == juce::File()) { std::cerr << "No patch given (see --help)\n"; return false; }
    if (args.sampleRate < 8000 || args.block < 1) { std::cerr << "--sample-rate or --block out of range\n"; return false; }
    if (! args.checkOnly && args.out == juce::File() && args.fingerprint == juce::File())
    {
        std::cerr << "Nothing to write: give -o OUT.wav and/or --fingerprint OUT.json\n";
        return false;
    }
    return true;
}

/*  Loads a patch file the way the editor's Load does (so a project folder's
    project.json finds its graphs/ next to it), then re-saves it as one
    self-contained bundle: the text the plugin's own state restore takes. */
bool bundleFromFile (const juce::File& file, juce::String& bundle, juce::String& error)
{
    if (! file.existsAsFile()) { error = "no such file"; return false; }
    auto loaded = gallium::Project::loadFile (file);
    if (! loaded.success) { error = loaded.error; return false; }

    gallium::NodeGraph graph;
    gallium::Project project (graph);
    for (auto& n : loaded.root->getNodes())  graph.addNode (n);
    for (auto& m : loaded.root->getMacros()) graph.addMacro (m);
    graph.voiceBoxes = loaded.root->voiceBoxes;
    project.adopt (loaded);
    bundle = project.toHostStateText();
    return true;
}

/*  A host transport that is always playing, from the start, at a fixed tempo. */
struct Transport : juce::AudioPlayHead
{
    double bpm = 120.0, ppq = 0.0, seconds = 0.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm (bpm);
        info.setPpqPosition (ppq);
        info.setTimeInSeconds (seconds);
        info.setIsPlaying (true);
        info.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        return info;
    }
};

double toDb (double power) { return power > 1.0e-12 ? 10.0 * std::log10 (power) : -120.0; }

/*  Every 50 ms: the loudness of the mid (L+R) and side (L-R) signals, and
    the energy of the mid signal in 29 third-octave bands (25 Hz to 16 kHz),
    in dB. Small enough to keep in git and review in a diff; detailed enough
    to catch a changed filter, envelope, tuning, delay time, stereo image or
    a node that went silent. */
juce::String fingerprint (const juce::AudioBuffer<float>& audio, int rate, int nonFinite, double renderSeconds)
{
    constexpr int numBands = 29, fftOrder = 12, fftSize = 1 << fftOrder;
    // Band b is centred on 1 kHz * 2^((b - 16) / 3): 24.8 Hz ... 16 kHz.
    auto centre = [] (int b) { return 1000.0 * std::pow (2.0, (b - 16) / 3.0); };
    auto edge   = [&] (int b) { return centre (b) * std::pow (2.0, -1.0 / 6.0); };   // lower edge of band b
    const int window = juce::roundToInt (rate * 0.05);
    juce::dsp::FFT fft (fftOrder);
    std::vector<float> data ((size_t) fftSize * 2), hann ((size_t) window);
    double hannSum = 0.0;
    for (int i = 0; i < window; ++i)
    {
        hann[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * i / (window - 1)));
        hannSum += hann[(size_t) i];
    }
    // A full-scale sine reads close to 0 dB in its band.
    const double norm = 2.0 / (hannSum * hannSum);

    const auto* L = audio.getReadPointer (0);
    const auto* R = audio.getReadPointer (1);
    juce::String frames;
    double totalPower = 0.0, peak = 0.0;
    const int numFrames = audio.getNumSamples() / window;
    for (int f = 0; f < numFrames; ++f)
    {
        double mid = 0.0, side = 0.0;
        std::fill (data.begin(), data.end(), 0.0f);
        for (int i = 0; i < window; ++i)
        {
            const double l = L[f * window + i], r = R[f * window + i];
            const double m = 0.5 * (l + r), s = 0.5 * (l - r);
            mid += m * m; side += s * s;
            peak = std::max (peak, std::max (std::abs (l), std::abs (r)));
            data[(size_t) i] = (float) m * hann[(size_t) i];
        }
        totalPower += mid;
        fft.performFrequencyOnlyForwardTransform (data.data(), true);

        juce::String row;
        row << "[" << juce::String (toDb (mid / window) + 3.0103, 1) << ", " << juce::String (toDb (side / window) + 3.0103, 1);
        for (int b = 0; b < numBands; ++b)
        {
            const int lo = juce::jmax (1, (int) std::ceil (edge (b) * fftSize / rate));
            const int hi = juce::jmin (fftSize / 2, juce::jmax (lo + 1, (int) std::ceil (edge (b + 1) * fftSize / rate)));
            double e = 0.0;
            for (int k = lo; k < hi; ++k) e += (double) data[(size_t) k] * data[(size_t) k];
            row << ", " << juce::String (toDb (e * norm), 1);
        }
        row << "]";
        frames << "    " << row << (f + 1 < numFrames ? ",\n" : "\n");
    }

    juce::String columns ("\"mid\", \"side\"");
    for (int b = 0; b < numBands; ++b)
    {
        const auto c = centre (b);
        columns << ", \"" << (c < 1000.0 ? juce::String (juce::roundToInt (c))
                                         : juce::String (c / 1000.0, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + "k") << "\"";
    }

    juce::String json;
    json << "{\n"
         << "  \"format\": \"gallium-fingerprint\",\n"
         << "  \"version\": " << fingerprintVersion << ",\n"
         << "  \"sampleRate\": " << rate << ",\n"
         << "  \"windowSeconds\": 0.05,\n"
         << "  \"columns\": [" << columns << "],\n"
         << "  \"loudnessDb\": " << juce::String (toDb (totalPower / juce::jmax (1, numFrames * window)) + 3.0103, 2) << ",\n"
         << "  \"peakDb\": " << juce::String (peak > 0.0 ? 20.0 * std::log10 (peak) : -120.0, 2) << ",\n"
         << "  \"nonFinite\": " << nonFinite << ",\n"
         << "  \"renderSeconds\": " << juce::String (renderSeconds, 3) << ",\n"
         << "  \"frames\": [\n" << frames << "  ]\n"
         << "}\n";
    return json;
}
} // namespace

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juce;   // the processor's nodes use message-thread classes (no window is opened)
    juce::StringArray a;
    for (int i = 1; i < argc; ++i) a.add (juce::CharPointer_UTF8 (argv[i]));
    Args args;
    if (! parseArgs (a, args)) return 1;
    auto say = [&] (const juce::String& s) { if (! args.quiet) std::cout << s << std::endl; };
    if (args.fixedSeed)
        gallium::RandomNode::useFixedSeeds (args.seed);   // before any node is made

    juce::String bundle, error;
    if (! bundleFromFile (args.patch, bundle, error))
    {
        std::cerr << "Couldn't load " << args.patch.getFullPathName() << ": " << error << "\n";
        return 2;
    }

    // MIDI: every track merged, timestamps in seconds.
    juce::MidiMessageSequence midi;
    double midiEnd = 0.0, fileBpm = -1.0;
    if (args.midi != juce::File())
    {
        juce::FileInputStream in (args.midi);
        juce::MidiFile mf;
        if (! in.openedOk() || ! mf.readFrom (in))
        {
            std::cerr << "Couldn't read MIDI file " << args.midi.getFullPathName() << "\n";
            return 2;
        }
        juce::MidiMessageSequence tempos;
        mf.findAllTempoEvents (tempos);
        if (tempos.getNumEvents() > 0)
            fileBpm = 60.0 / tempos.getEventPointer (0)->message.getTempoSecondsPerQuarterNote();
        mf.convertTimestampTicksToSeconds();
        for (int t = 0; t < mf.getNumTracks(); ++t)
            midi.addSequence (*mf.getTrack (t), 0.0);
        midi.updateMatchedPairs();
        midiEnd = midi.getEndTime();
    }

    // Input audio, converted to the render rate.
    juce::AudioBuffer<float> input;
    if (args.input != juce::File())
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (args.input));
        if (reader == nullptr)
        {
            std::cerr << "Couldn't read audio file " << args.input.getFullPathName() << "\n";
            return 2;
        }
        juce::AudioBuffer<float> raw (2, (int) reader->lengthInSamples);
        reader->read (&raw, 0, (int) reader->lengthInSamples, 0, true, reader->numChannels > 1);
        if (reader->numChannels == 1) raw.copyFrom (1, 0, raw, 0, 0, raw.getNumSamples());
        const double ratio = reader->sampleRate / args.sampleRate;
        input.setSize (2, (int) std::ceil (raw.getNumSamples() / ratio));
        for (int c = 0; c < 2; ++c)
        {
            juce::LagrangeInterpolator interp;
            interp.process (ratio, raw.getReadPointer (c), input.getWritePointer (c), input.getNumSamples(),
                            raw.getNumSamples(), 0);
        }
    }

    const double seconds = args.seconds > 0.0 ? args.seconds
                         : (midiEnd > 0.0 || input.getNumSamples() > 0)
                               ? std::max (midiEnd, input.getNumSamples() / (double) args.sampleRate) + args.tail
                               : 5.0;
    Transport transport;
    transport.bpm = args.bpm > 0.0 ? args.bpm : (fileBpm > 0.0 ? fileBpm : 120.0);

    // A processor with a saved state handed over exactly as a DAW restores a session.
    auto openSession = [&] (const juce::MemoryBlock& state)
    {
        auto p = std::make_unique<GalliumAudioProcessor>();
        p->setRateAndBufferSizeDetails (args.sampleRate, args.block);
        p->prepareToPlay (args.sampleRate, args.block);
        p->setStateInformation (state.getData(), (int) state.getSize());
        p->setPlayHead (&transport);
        return p;
    };

    juce::MemoryBlock patchState;
    juce::MemoryOutputStream (patchState, false).writeString (bundle);
    if (args.fixedSeed)
        gallium::RandomNode::useFixedSeeds (args.seed);   // restart the order: reading the patch above made nodes too
    auto processorPtr = openSession (patchState);
    auto& processor = *processorPtr;
    if (processor.graph.getNodes().empty())
    {
        std::cerr << "Couldn't load " << args.patch.getFullPathName() << " into the processor\n";
        return 2;
    }

    if (args.checkOnly)
    {
        say ("OK: " + args.patch.getFileName() + " loads (" + juce::String (processor.graph.getNodes().size()) + " nodes)");
        return 0;
    }

    const int total = (int) std::ceil (seconds * args.sampleRate);

    // Plays the whole input through `p` into `out`, block by block like a host.
    auto play = [&] (GalliumAudioProcessor& p, juce::AudioBuffer<float>& out, int& nonFinite)
    {
        out.setSize (2, total);
        out.clear();
        nonFinite = 0;
        juce::AudioBuffer<float> block (2, args.block);
        int nextEvent = 0;
        for (int start = 0; start < total; start += args.block)
        {
            const int n = juce::jmin (args.block, total - start);
            block.setSize (2, n, false, false, true);
            block.clear();
            if (start < input.getNumSamples())
                for (int c = 0; c < 2; ++c)
                    block.copyFrom (c, 0, input, c, start, juce::jmin (n, input.getNumSamples() - start));

            juce::MidiBuffer events;
            const double blockEnd = (start + n) / (double) args.sampleRate;
            while (nextEvent < midi.getNumEvents())
            {
                const auto& m = midi.getEventPointer (nextEvent)->message;
                if (m.getTimeStamp() >= blockEnd) break;
                if (! m.isMetaEvent())
                    events.addEvent (m, juce::jlimit (0, n - 1, (int) std::floor (m.getTimeStamp() * args.sampleRate) - start));
                ++nextEvent;
            }

            transport.seconds = start / (double) args.sampleRate;
            transport.ppq = transport.seconds * transport.bpm / 60.0;
            p.processBlock (block, events);

            for (int c = 0; c < 2; ++c)
            {
                auto* d = block.getWritePointer (c);
                for (int i = 0; i < n; ++i)
                    if (! std::isfinite (d[i])) { ++nonFinite; d[i] = 0.0f; }
                out.copyFrom (c, start, block, c, 0, n);
            }
        }
    };

    if (args.roundtrip)
    {
        // Every macro moved off its saved value, the way automation (or the
        // user turning a knob in the DAW) would, so the saved state has
        // something to remember beyond what the patch file says.
        int moved = 0;
        for (auto* param : processor.getParameters())
        {
            const float v = 0.15f + 0.7f * std::fmod (0.37f * (float) (moved + 1), 1.0f);
            param->setValueNotifyingHost (v);
            ++moved;
        }
    }

    juce::AudioBuffer<float> out;
    int nonFinite = 0;
    const auto started = juce::Time::getMillisecondCounterHiRes();
    play (processor, out, nonFinite);
    const double renderSeconds = (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0;

    if (args.roundtrip)
    {
        juce::MemoryBlock saved;
        processor.getStateInformation (saved);
        processor.releaseResources();

        if (args.fixedSeed)
            gallium::RandomNode::useFixedSeeds (args.seed);   // the reopened instance's Random nodes get the same seeds

        auto reopened = openSession (saved);
        juce::AudioBuffer<float> again;
        int nonFiniteAgain = 0;
        play (*reopened, again, nonFiniteAgain);

        juce::MemoryBlock savedAgain;
        reopened->getStateInformation (savedAgain);
        reopened->releaseResources();

        int differing = 0, firstAt = -1;
        float worst = 0.0f;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < total; ++i)
            {
                const float d = std::abs (out.getSample (c, i) - again.getSample (c, i));
                if (d > 0.0f) { ++differing; worst = juce::jmax (worst, d); if (firstAt < 0 || i < firstAt) firstAt = i; }
            }

        out.makeCopyOf (again);
        nonFinite = nonFiniteAgain;

        if (differing > 0)
        {
            std::cerr << args.patch.getFileName() << ": reopening the saved state changed the sound: " << differing
                      << " samples differ, by up to " << juce::Decibels::gainToDecibels (worst, -200.0f)
                      << " dBFS, from " << juce::String (firstAt / (double) args.sampleRate, 3) << " s\n";
            return 4;
        }
        if (saved != savedAgain)
        {
            std::cerr << args.patch.getFileName() << ": saving the reopened instance gave a different state than was loaded\n";
            return 4;
        }
        say (args.patch.getFileName() + ": reopened from saved state, identical (" + juce::String (saved.getSize()) + " bytes of state)");
    }
    else
    {
        processor.releaseResources();
    }

    if (args.out != juce::File())
    {
        args.out.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (new juce::FileOutputStream (args.out),
                                                         args.sampleRate, 2, args.asFloat ? 32 : 24, {}, 0));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (out, 0, out.getNumSamples()))
        {
            std::cerr << "Couldn't write " << args.out.getFullPathName() << "\n";
            return 2;
        }
    }
    if (args.fingerprint != juce::File())
        args.fingerprint.replaceWithText (fingerprint (out, args.sampleRate, nonFinite, renderSeconds));

    say (args.patch.getFileName() + ": " + juce::String (seconds, 2) + " s rendered in " + juce::String (renderSeconds, 2)
         + " s (" + juce::String (seconds / juce::jmax (1.0e-6, renderSeconds), 1) + "x real time), peak "
         + juce::String (juce::Decibels::gainToDecibels (out.getMagnitude (0, out.getNumSamples()), -120.0f), 1) + " dBFS");
    if (nonFinite > 0)
    {
        std::cerr << "Output contained " << nonFinite << " NaN/infinite samples (written as silence)\n";
        return 3;
    }
    return 0;
}
