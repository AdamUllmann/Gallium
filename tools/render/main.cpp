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
                       [--roundtrip] [--tail-check] [--rt-check] [--newer-state-check]
                       [--effects-check] [--switch-check] [--packs-check] [--tune-check]
       gallium-render --build-info
       gallium-render --arp-check
       gallium-render --listen-check
       gallium-render --resample-check
       gallium-render --keep-check
       gallium-render --macros-check
       gallium-render --filter-check
       gallium-render --text-check
       gallium-render --layout-check
       gallium-render --keys-check
       gallium-render --off-check
       gallium-render --update-check
       gallium-render --voices-check
       gallium-render --unison-check
       gallium-render --warp-check
       gallium-render --move-check
       gallium-render --stress SEED[:STEPS] [--one-thread]

    This is a developer tool: its options and the fingerprint format may
    change as Gallium does (the fingerprint carries a version number).
*/
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "Graph/Project.h"
#include "Graph/NodeGraph.h"
#include "Graph/NodeTypes.h"
#include "Graph/EffectChain.h"
#include "Graph/EffectLibrary.h"
#include "Graph/PatchLibrary.h"
#include "Nodes/AudioOutputNode.h"
#include "Nodes/SubgraphNode.h"
#include "Nodes/OscillatorNode.h"
#include "Nodes/RandomNode.h"
#include "Nodes/SamplerNode.h"
#include "ArpCheck.h"
#include "KeepCheck.h"
#include "KeysCheck.h"
#include "LayoutCheck.h"
#include "ListenCheck.h"
#include "FilterCheck.h"
#include "TextCheck.h"
#include "TuneCheck.h"
#include "LoudCheck.h"
#include "MacroCheck.h"
#include "PackCheck.h"
#include "RealtimeCheck.h"
#include "ResampleCheck.h"
#include "SoundsCheck.h"
#include "UpdateCheck.h"
#include "MoveCheck.h"
#include "OffCheck.h"
#include "StressCheck.h"
#include "UnisonCheck.h"
#include "VoicesCheck.h"
#include "WarpCheck.h"
#include "WavetableCheck.h"

#include <thread>

#if defined(__GLIBC__)
 #include <gnu/libc-version.h>
#endif

#include <cmath>
#include <iostream>
#include <atomic>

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
  --tail-check             Check the tail the plugin reports to hosts is long
                           enough: render until the input (MIDI or audio) ends
                           plus the reported tail -- where a host would stop
                           -- and require the sound to have fallen 60 dB below
                           its peak by then. Ignores --seconds.
  --rt-check               (Linux) Check the audio thread never allocates or
                           frees memory or locks a mutex. Plays on its own
                           thread while this one does what a host and the
                           editor do meanwhile: moves parameters, saves the
                           state, rebuilds the graph, redraws custom waves and
                           reloads samples. Prints where any such
                           call came from.
  --roundtrip              Check that saving and reopening changes nothing, the
                           way a DAW does it: load the patch, move every macro
                           (as automation would), play, save the plugin state,
                           load it into a fresh instance and play the same
                           input again. The two renders must match exactly;
                           -o and --fingerprint get the reopened one. Use with
                           --seed if the patch has Random nodes.
  --newer-state-check      Check what happens when a DAW project holds this
                           patch as a newer Gallium saved it (a format version
                           this one can't read): it must be reported, saved
                           back byte for byte, stay silent, and be replaced
                           once a patch is loaded or the patch is edited.
                           See docs/dev/COMPATIBILITY.md.
  --effects-check          Check the built-in effects and the effect chain
                           before Audio Out, with this patch as the source:
                           every effect loads, follows the Left/Right
                           convention, plays without NaN and doesn't run away
                           when the sound going in is far too loud; adding one
                           twice links to one saved graph; adding, moving
                           and removing keep the chain joined up; bypassed
                           effects pass the source through unchanged; and
                           the chain survives saving and reopening.
  --switch-check           Load the demo patches one after another, starting
                           from this one, while an audio thread keeps
                           playing: nothing may crash or go NaN, and every
                           macro must keep the value its patch saved.
  --packs-check            Check patch packs, in a temporary folder with this
                           patch in them: adding, listing and saving one,
                           several in a file, samples that come with one, and
                           damaged or hostile files.
  --tune-check             Check Pitch Correction, as this patch and as the
                           built-in effect: a sine slides through every key and
                           scale, and each note of it has to come out in tune.
  --arp-check              Check which notes an Arpeggiator plays and exactly
                           when: its shapes, patterns, rates, swing and gate,
                           with a host that plays, stops, loops and jumps, at
                           several tempos and block sizes. Needs no patch.
  --listen-check           Check which notes an Audio to MIDI plays from what
                           it hears and exactly when: by level, by value and
                           following the pitch, at several block sizes. Needs
                           no patch.
  --resample-check         Check that a recording made by Resample is what it
                           was made from, stays up to date with it, is saved
                           and undone, and works in subgraphs and voice boxes.
                           Needs no patch.
  --keep-check             Check that Keep that remembers all of what was
                           heard, in order and with its keys, in memory and in
                           its temporary file, and plays it back. Needs no
                           patch.
  --macros-check           Check that a macro can turn every input of every
                           node, and lets go of it without a jump. Needs no
                           patch.
  --filter-check           Check that a Filter sounds the way the curve on its
                           node says, and that the curve follows its Cutoff.
                           Needs no patch.
  --sounds-check           Check that the audio files patches play are found,
                           copied, kept in a host's project, shared and
                           missed as they should be, and that none of the
                           user's own is ever changed. Needs no patch.
  --wavetable-check        Check that a wavetable plays each harmonic at its
                           level and nothing else, moves without clicks, and
                           is read from files and saved as it should be, and
                           that the waveform editor makes the harmonics that
                           were asked for. Needs no patch.
  --text-check             Check that applying each demo patch's own text (the
                           Text view) changes nothing, and that voice boxes
                           keep their nodes. Needs no patch.
  --layout-check           Check that nothing on a node lies over anything
                           else or sticks out, in every form it has and in
                           every built-in skin, and that no nodes of a
                           built-in patch lie over each other. Prints how big
                           each is. Needs no patch.
  --keys-check             Check that keys pressed on a MIDI In itself play
                           like ones from outside, only there, and that none
                           can get stuck. Needs no patch.
  --off-check              Check what every kind of node does while it's turned
                           off, that turning it on again leaves no trace, and
                           that neither clicks. Needs no patch.
  --update-check           Check what's made of the page that says which
                           version is the latest, and when that's mentioned.
                           Nothing goes online. Needs no patch.
  --voices-check           Check how many notes Poly plays at once, and which
                           one gives way when there are more. Needs no patch.
  --unison-check           Check that Unison is as loud as one copy, even on
                           both sides and the same at any block size, and that
                           a stereo cable is two in one. Needs no patch.
  --warp-check             Check that an Oscillator's Warps add nothing that
                           isn't a harmonic, do nothing until they're turned,
                           and don't click. Needs no patch.
  --stress SEED[:STEPS]    Edit at random while playing, for finding crashes
                           (docs/dev/TESTING.md). Needs no patch.
  --move-check             Check what's added to move a knob, on every knob of
                           every built-in patch. Needs no patch.
  --build-info             Print the compiler and platform this was built with
                           (what tests/audio/run.py --cpu checks before
                           comparing instruction counts) and exit.
  -q, --quiet              Print nothing but errors.
  -h, --help               This text.

Exit status: 0 success, 1 bad arguments, 2 the patch or a file couldn't be
loaded, 3 the output contains NaN or infinity, 4 --roundtrip found a
difference, 5 --rt-check found the audio thread allocating, freeing or
locking, 6 --tail-check found the reported tail too short, 7
--newer-state-check failed, 8 --effects-check failed, 9 --switch-check
failed, 10 --packs-check failed, 11 --arp-check failed, 12 --macros-check
failed, 13 --filter-check failed, 14 --text-check failed, 15 --listen-check
failed, 16 --resample-check failed, 17 --keep-check failed, 18 --tune-check
failed, 19 --sounds-check failed, 20 --wavetable-check failed,
21 --update-check failed, 22 --voices-check failed,
23 --unison-check failed, 24 --move-check failed, 25 --stress failed,
26 --layout-check failed, 27 --keys-check failed,
28 --off-check failed, 29 --warp-check failed.
)";
}

struct Args
{
    juce::File patch, out, midi, input, fingerprint;
    double seconds = -1.0, tail = 2.0, bpm = -1.0;
    juce::int64 seed = 0; bool fixedSeed = false;
    int sampleRate = 48000, block = 512;
    bool asFloat = false, checkOnly = false, quiet = false, roundtrip = false, tailCheck = false, rtCheck = false,
         newerStateCheck = false, effectsCheck = false, switchCheck = false, packsCheck = false, tuneCheck = false, arpCheck = false, listenCheck = false, resampleCheck = false, keepCheck = false, macrosCheck = false, filterCheck = false, textCheck = false, soundsCheck = false, wavetableCheck = false, updateCheck = false, voicesCheck = false, unisonCheck = false, moveCheck = false, layoutCheck = false, keysCheck = false, offCheck = false, warpCheck = false, oneThread = false;
    juce::String stress;
};

// The compiler, architecture and OS -- instruction counts (run.py --cpu) are
// only comparable between binaries that share all three.
std::string buildInfo()
{
    std::string compiler =
   #if defined(__clang__)
        "Clang " __clang_version__;
   #elif defined(__GNUC__)
        "GCC " __VERSION__;
   #elif defined(_MSC_VER)
        "MSVC " + std::to_string (_MSC_FULL_VER);
   #else
        "unknown compiler";
   #endif
    const char* arch =
   #if defined(__x86_64__) || defined(_M_X64)
        "x86_64";
   #elif defined(__aarch64__) || defined(_M_ARM64)
        "arm64";
   #else
        "unknown arch";
   #endif
    std::string info = compiler + ", " + arch + ", " + juce::SystemStats::getOperatingSystemName().toStdString();
   #if defined(__GLIBC__)
    info += ", glibc " + std::string (gnu_get_libc_version()); // its maths functions count too
   #endif
    return info;
}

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
        else if (k == "--build-info")              { std::cout << buildInfo() << std::endl; std::exit (0); }
        else if (k == "--arp-check")               args.arpCheck = true;
        else if (k == "--listen-check")            args.listenCheck = true;
        else if (k == "--resample-check")          args.resampleCheck = true;
        else if (k == "--keep-check")              args.keepCheck = true;
        else if (k == "--macros-check")            args.macrosCheck = true;
        else if (k == "--filter-check")            args.filterCheck = true;
        else if (k == "--text-check")              args.textCheck = true;
        else if (k == "--layout-check")            args.layoutCheck = true;
        else if (k == "--keys-check")              args.keysCheck = true;
        else if (k == "--off-check")               args.offCheck = true;
        else if (k == "--sounds-check")            args.soundsCheck = true;
        else if (k == "--wavetable-check")         args.wavetableCheck = true;
        else if (k == "--update-check")            args.updateCheck = true;
        else if (k == "--voices-check")            args.voicesCheck = true;
        else if (k == "--unison-check")            args.unisonCheck = true;
        else if (k == "--warp-check")              args.warpCheck = true;
        else if (k == "--move-check")              args.moveCheck = true;
        else if (k == "--one-thread")              args.oneThread = true;
        else if (k == "--stress")                  args.stress = value();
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
        else if (k == "--tail-check")              args.tailCheck = true;
        else if (k == "--newer-state-check")       args.newerStateCheck = true;
        else if (k == "--effects-check")           args.effectsCheck = true;
        else if (k == "--switch-check")            args.switchCheck = true;
        else if (k == "--packs-check")             args.packsCheck = true;
        else if (k == "--tune-check")              args.tuneCheck = true;
        else if (k == "--rt-check")                args.rtCheck = true;
        else if (k == "-q" || k == "--quiet")      args.quiet = true;
        else if (k.startsWith ("-"))               { std::cerr << "Unknown option " << k << " (see --help)\n"; return false; }
        else if (args.patch == juce::File())       args.patch = file (k);
        else                                       { std::cerr << "Unexpected argument " << k << "\n"; return false; }
    }
    if (args.arpCheck || args.listenCheck || args.resampleCheck || args.keepCheck || args.macrosCheck || args.filterCheck || args.textCheck || args.soundsCheck || args.wavetableCheck || args.updateCheck || args.voicesCheck || args.unisonCheck || args.moveCheck || args.layoutCheck || args.keysCheck || args.offCheck || args.warpCheck || args.stress.isNotEmpty()) return true;
    if (args.patch == juce::File()) { std::cerr << "No patch given (see --help)\n"; return false; }
    if (args.sampleRate < 8000 || args.block < 1) { std::cerr << "--sample-rate or --block out of range\n"; return false; }
    if (! args.checkOnly && ! args.newerStateCheck && ! args.effectsCheck && ! args.switchCheck && ! args.packsCheck && ! args.tuneCheck && args.out == juce::File() && args.fingerprint == juce::File())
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

    if (args.arpCheck)
    {
        if (! checkArpeggiator())
            return 11;
        say ("OK: an Arpeggiator plays the right notes at the right moments");
        return 0;
    }

    if (args.listenCheck)
    {
        if (! checkListening())
            return 15;
        say ("OK: an Audio to MIDI plays the right notes at the right moments");
        return 0;
    }

    if (args.resampleCheck)
    {
        if (! checkResampling())
            return 16;
        say ("OK: a recording is what it was made from, and stays up to date with it");
        return 0;
    }

    if (args.warpCheck)
    {
        if (! checkWarps())
            return 29;
        say ("OK: Warps add nothing that isn't a harmonic, do nothing until they're turned, and don't click");
        return 0;
    }

    if (args.unisonCheck)
    {
        if (! checkUnison())
            return 23;
        say ("OK: Unison is as loud as one copy and even on both sides, and a stereo cable is two in one");
        return 0;
    }

    if (args.stress.isNotEmpty())
    {
        const auto steps = args.stress.fromFirstOccurrenceOf (":", false, false).getIntValue();
        return runStress (args.stress.getIntValue(), steps > 0 ? steps : 500, ! args.oneThread) ? 0 : 25;
    }

    if (args.moveCheck)
    {
        if (! checkMoving())
            return 24;
        say ("OK: what's added to move a knob is wired, clear of everything else, and moves it from where it was");
        return 0;
    }

    if (args.voicesCheck)
    {
        if (! checkVoices())
            return 22;
        say ("OK: Poly plays as many notes as it's set to, and the oldest gives way to the newest");
        return 0;
    }

    if (args.updateCheck)
    {
        if (! checkUpdates())
            return 21;
        say ("OK: a newer version is told from an older one, and mentioned when it should be");
        return 0;
    }

    if (args.wavetableCheck)
    {
        if (! checkWavetables())
            return 20;
        say ("OK: a wavetable has all its harmonics and nothing else, and moves without clicks");
        return 0;
    }

    if (args.soundsCheck)
    {
        if (! checkSounds())
            return 19;
        say ("OK: the audio files patches play are found, copied, kept and shared as they should be");
        return 0;
    }

    if (args.keepCheck)
    {
        if (! checkKeepThat())
            return 17;
        say ("OK: Keep that remembers what was heard, and plays it back");
        return 0;
    }

    if (args.filterCheck)
    {
        if (! checkFilter())
            return 13;
        say ("OK: a Filter sounds the way its curve says, and the curve follows it");
        return 0;
    }

    if (args.textCheck)
    {
        if (! checkText())
            return 14;
        say ("OK: applying a patch's own text changes nothing");
        return 0;
    }

    if (args.layoutCheck)
    {
        if (! checkLayout())
            return 26;
        say ("OK: nothing on a node is over anything else, in any skin, and no node of a built-in patch is over another");
        return 0;
    }

    if (args.keysCheck)
    {
        if (! checkKeys())
            return 27;
        say ("OK: keys pressed on a MIDI In play there, and none gets stuck");
        return 0;
    }

    if (args.offCheck)
    {
        if (! checkOff())
            return 28;
        say ("OK: a node that's turned off gets out of the way, and turned on again it's as if it had never been");
        return 0;
    }

    if (args.macrosCheck)
    {
        if (! checkMacros())
            return 12;
        say ("OK: a macro turns every input, and lets go without a jump");
        return 0;
    }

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

    double seconds = args.seconds > 0.0 ? args.seconds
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
        p->getRecordings().setTempo (transport.bpm); // no host project here to have saved it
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
    if (const auto why = processor.getUnopenedStateReason(); why.isNotEmpty())
    {
        std::cerr << "Couldn't load " << args.patch.getFullPathName() << " into the processor: " << why << "\n";
        return 2;
    }

    if (args.newerStateCheck)
    {
        // The patch as a newer Gallium would save it: a format version this
        // one can't read, and something it has never heard of.
        auto future = juce::JSON::parse (bundle);
        if (auto* o = future.getDynamicObject())
        {
            o->setProperty ("version", 999);
            o->setProperty ("savedby", "Gallium 99.0.0");
            o->setProperty ("somethingNew", true);
        }
        juce::MemoryBlock newerState;
        juce::MemoryOutputStream (newerState, false).writeString (juce::JSON::toString (future, true));

        bool ok = true;
        auto fail = [&ok] (const juce::String& what) { std::cerr << "newer-state check: " << what << "\n"; ok = false; };
        auto savedState = [] (GalliumAudioProcessor& p) { juce::MemoryBlock b; p.getStateInformation (b); return b; };

        // Reported, kept byte for byte, and silent even with notes playing.
        auto p = openSession (newerState);
        const auto reason = p->getUnopenedStateReason();
        if (! reason.contains ("newer version") || ! reason.contains ("Gallium 99.0.0"))
            fail ("not reported as made with a newer Gallium (reason: \"" + reason + "\")");
        if (savedState (*p) != newerState)
            fail ("the patch wasn't saved back unchanged");
        if (savedState (*p) != newerState)
            fail ("the patch wasn't saved back unchanged the second time");
        {
            juce::AudioBuffer<float> buffer (2, args.block);
            float peak = 0.0f;
            for (int i = 0; i < 40; ++i)
            {
                juce::MidiBuffer notes;
                if (i == 0)
                    notes.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
                buffer.clear();
                p->processBlock (buffer, notes);
                peak = std::max (peak, buffer.getMagnitude (0, buffer.getNumSamples()));
            }
            if (peak > 0.0f)
                fail ("it isn't silent (peak " + juce::String (peak) + ")");
        }

        // The host loading another patch into it replaces the kept one.
        p->setStateInformation (patchState.getData(), (int) patchState.getSize());
        if (p->getUnopenedStateReason().isNotEmpty())
            fail ("loading a patch didn't replace the kept one");
        if (savedState (*p) == newerState)
            fail ("the kept patch is still saved after another was loaded");

        // So does the user building a patch of their own in its place.
        auto q = openSession (newerState);
        q->graph.addNode (gallium::createNode (gallium::NodeType::oscillator, "added-by-the-user"));
        q->notifyGraphChanged();
        if (q->getUnopenedStateReason().isNotEmpty())
            fail ("editing the patch didn't replace the kept one");
        if (savedState (*q) == newerState)
            fail ("the kept patch is still saved after the patch was edited");

        if (! ok)
            return 7;
        say ("OK: " + args.patch.getFileName() + ": a newer Gallium's patch is kept, saved back unchanged and silent, "
             "and replaced once a patch is loaded or edited");
        return 0;
    }

    if (args.packsCheck)
    {
        if (! checkPacks (args.patch.loadFileAsString()))
            return 10;
        say ("OK: packs are added, listed, saved and refused as they should be");
        return 0;
    }

    if (args.tuneCheck)
    {
        if (! checkTuning (args.patch.loadFileAsString()))
            return 18;
        say ("OK: a sine slides through every key and scale, and every note comes out in tune");
        return 0;
    }

    if (args.switchCheck)
    {
        std::vector<juce::String> texts { args.patch.loadFileAsString() };
        for (auto& p : gallium::patches::demos())
            texts.push_back (p.builtInText);

        GalliumAudioProcessor p;
        p.setPlayConfigDetails (2, 2, args.sampleRate, 64);
        p.prepareToPlay (args.sampleRate, 64);

        std::atomic<bool> stop { false }, bad { false };
        std::atomic<int> blocks { 0 };
        std::thread audio ([&]
        {
            juce::AudioBuffer<float> buffer (2, 64);
            while (! stop)
            {
                juce::MidiBuffer midi;
                if (blocks % 200 == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
                if (blocks % 200 == 100)
                    midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
                buffer.clear();
                p.processBlock (buffer, midi);
                if (! std::isfinite (buffer.getMagnitude (0, 64)))
                    bad = true;
                ++blocks;
            }
        });

        int wrong = 0, loads = 0;
        const auto until = juce::Time::getMillisecondCounter() + 20000u;
        for (size_t i = 0; juce::Time::getMillisecondCounter() < until; ++i, ++loads)
        {
            // Back to the starting patch (with macros, ideally) every other time.
            const auto& text = texts[i % 2 == 0 ? 0 : 1 + (i / 2) % (texts.size() - 1)];
            juce::MemoryBlock state;
            juce::MemoryOutputStream (state, false).writeString (text);
            p.setStateInformation (state.getData(), (int) state.getSize()); // as a host does

            const int from = blocks;
            while (blocks < from + 3)
                juce::Thread::yield();

            const auto saved = juce::JSON::parse (text)["root"]["macros"];
            const auto& now = p.graph.getMacros();
            for (int m = 0; m < juce::jmin (saved.size(), (int) now.size()); ++m)
                if (std::abs (now[(size_t) m]->value.load() - (float) saved[m]["value"]) > 0.0051f) // parameters move in steps of 0.01
                {
                    if (++wrong <= 5)
                        std::cerr << "switch check: macro \"" << saved[m]["name"].toString() << "\" is "
                                  << now[(size_t) m]->value.load() << ", saved as " << saved[m]["value"].toString() << "\n";
                }
        }

        stop = true;
        audio.join();
        if (bad)
            std::cerr << "switch check: the output went NaN or infinite\n";
        if (wrong > 0 || bad)
        {
            std::cerr << "switch check: " << wrong << " wrong macro values in " << loads << " loads\n";
            return 9;
        }
        say ("OK: " + juce::String (loads) + " patches loaded while playing, every macro as saved");
        return 0;
    }

    if (args.effectsCheck)
    {
        bool ok = true;
        auto fail = [&ok] (const juce::String& what) { std::cerr << "effects check: " << what << "\n"; ok = false; };
        const auto& effects = gallium::effects::builtIn();
        if (effects.size() < 2)
            fail ("only " + juce::String ((int) effects.size()) + " built-in effects (is Resources/Effects/index.json built in?)");

        // A second or so with a chord held, in blocks like a host.
        auto render = [&] (GalliumAudioProcessor& p, int blocks)
        {
            juce::AudioBuffer<float> out (2, blocks * args.block);
            juce::AudioBuffer<float> block (2, args.block);
            for (int b = 0; b < blocks; ++b)
            {
                juce::MidiBuffer notes;
                if (b == 0)
                    for (int note : { 48, 55, 60, 64 })
                        notes.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
                block.clear();
                for (int c = 0; c < 2 && b * args.block < input.getNumSamples(); ++c)
                    block.copyFrom (c, 0, input, c, b * args.block, juce::jmin (args.block, input.getNumSamples() - b * args.block));
                p.processBlock (block, notes);
                for (int c = 0; c < 2; ++c)
                    out.copyFrom (c, b * args.block, block, c, 0, args.block);
            }
            return out;
        };
        auto finite = [] (const juce::AudioBuffer<float>& b)
        {
            for (int c = 0; c < b.getNumChannels(); ++c)
                for (int i = 0; i < b.getNumSamples(); ++i)
                    if (! std::isfinite (b.getSample (c, i)))
                        return false;
            return true;
        };
        auto pedalNames = [] (GalliumAudioProcessor& p)
        {
            juce::StringArray names;
            for (auto* pedal : gallium::chain::find (p.graph).pedals)
                if (auto* def = p.project.getLibrary().find (pedal->getDefinitionId()))
                    names.add (def->name);
            return names.joinIntoString (", ");
        };
        const int blocks = juce::jmax (8, (int) std::ceil (1.0 * args.sampleRate / args.block));

        if (args.fixedSeed) gallium::RandomNode::useFixedSeeds (args.seed);
        auto dryProcessor = openSession (patchState);
        const auto dry = render (*dryProcessor, blocks);

        if (args.fixedSeed) gallium::RandomNode::useFixedSeeds (args.seed);
        auto p = openSession (patchState);
        auto& root = p->graph;
        if (gallium::chain::find (root).output == nullptr)
            fail ("the patch has no Audio Out");
        const auto pedalsBefore = gallium::chain::find (root).pedals.size();

        // Every effect: loads, is the right shape, goes last in the chain.
        std::vector<juce::String> ids;
        for (size_t i = 0; i < effects.size() && ok; ++i)
        {
            const auto& fx = effects[i];
            juce::String id, again, err;
            if (! p->project.importGraphText (fx.text, id, err)) { fail (fx.name + " doesn't load: " + err); break; }
            if (! p->project.importGraphText (fx.text, again, err) || again != id)
                fail (fx.name + ": adding it twice made a second saved graph (" + id + ", " + again + ")");

            auto node = p->project.addLinkedNode (root, id, {}, err);
            if (node == nullptr) { fail (fx.name + ": no node: " + err); break; }
            if (! gallium::chain::isEffectShaped (*node))
                fail (fx.name + " hasn't got Left and Right inputs and outputs");
            if (! gallium::chain::insert (root, *node, -1))
                fail (fx.name + " couldn't go in the chain");
            const auto c = gallium::chain::find (root);
            if (c.pedals.empty() || c.pedals.back() != node.get())
                fail (fx.name + " isn't last in the chain after being added (chain: " + pedalNames (*p) + ")");
            ids.push_back (node->id);
        }
        p->notifyGraphChanged();

        // How late it says it is: Pitch Correction, and nothing else.
        const auto lateBy = [&fail] (GalliumAudioProcessor& late, double ms, const juce::String& when)
        {
            if (const int samples = juce::roundToInt (ms * 0.001 * late.getSampleRate()); late.getLatencySamples() != samples)
                fail (when + " the host is told it's " + juce::String (late.getLatencySamples()) + " samples late, not " + juce::String (samples));
        };
        lateBy (*dryProcessor, 0.0, "with no effects");
        lateBy (*p, 30.0, "with every effect");
        juce::MemoryBlock withAll;
        p->getStateInformation (withAll);
        lateBy (*openSession (withAll), 30.0, "reopened with every effect");

        const auto chainAfterAdding = gallium::chain::find (root);
        if (chainAfterAdding.pedals.size() != pedalsBefore + effects.size())
            fail ("expected " + juce::String ((int) (pedalsBefore + effects.size())) + " pedals, found "
                  + juce::String ((int) chainAfterAdding.pedals.size()));

        // Played all at once, it's sound, not NaN.
        const auto wet = render (*p, blocks);
        if (! finite (wet))
            fail ("the chain of every effect plays NaN or infinity");
        if (wet.getMagnitude (0, wet.getNumSamples()) <= 0.0f)
            fail ("the chain of every effect is silent");

        // Moving the first to the end, and back.
        if (ok && ids.size() >= 2)
        {
            auto* first = dynamic_cast<gallium::SubgraphNode*> (root.findNode (ids.front()));
            const auto last = (int) gallium::chain::find (root).pedals.size() - 1;
            gallium::chain::move (root, *first, last);
            auto c = gallium::chain::find (root);
            if (c.pedals.size() != chainAfterAdding.pedals.size() || c.pedals.back() != first)
                fail ("moving a pedal to the end lost or misplaced it (chain: " + pedalNames (*p) + ")");
            gallium::chain::move (root, *first, (int) pedalsBefore);
            c = gallium::chain::find (root);
            if (c.pedals.size() != chainAfterAdding.pedals.size() || c.pedals[pedalsBefore] != first)
                fail ("moving it back lost or misplaced it (chain: " + pedalNames (*p) + ")");
        }

        // Taking one out of the middle joins its neighbours.
        if (ok && ids.size() >= 3)
        {
            auto* middle = dynamic_cast<gallium::SubgraphNode*> (root.findNode (ids[1]));
            auto* before = gallium::chain::find (root).pedals[pedalsBefore];
            auto* after = gallium::chain::find (root).pedals[pedalsBefore + 2];
            gallium::chain::detach (root, *middle);
            root.removeNode (ids[1]);
            ids.erase (ids.begin() + 1);
            const auto c = gallium::chain::find (root);
            if (c.pedals.size() != chainAfterAdding.pedals.size() - 1)
                fail ("removing a pedal broke the chain (chain: " + pedalNames (*p) + ")");
            if (after->inputs[0]->sourceNode.load() != before || after->inputs[1]->sourceNode.load() != before)
                fail ("removing a pedal didn't join its neighbours");
        }

        // Bypassed, every effect passes the source straight through.
        for (auto& id : ids)
            if (auto* sub = dynamic_cast<gallium::SubgraphNode*> (root.findNode (id)))
                sub->off = true;
        p->notifyGraphChanged();
        lateBy (*p, 0.0, "with every effect bypassed");

        // The same patch again, so Random nodes and envelopes start where the dry one did.
        juce::MemoryBlock withChain;
        p->getStateInformation (withChain);
        if (args.fixedSeed) gallium::RandomNode::useFixedSeeds (args.seed);
        auto reopened = openSession (withChain);
        if (reopened->getUnopenedStateReason().isNotEmpty())
            fail ("the patch with the chain doesn't reopen: " + reopened->getUnopenedStateReason());
        const auto c2 = gallium::chain::find (reopened->graph);
        if (c2.pedals.size() != pedalsBefore + ids.size())
            fail ("after reopening: expected " + juce::String ((int) (pedalsBefore + ids.size())) + " pedals, found "
                  + juce::String ((int) c2.pedals.size()));
        int bypassedAfter = 0;
        for (auto* pedal : c2.pedals)
            bypassedAfter += pedal->off.load() ? 1 : 0;
        if (bypassedAfter != (int) ids.size())
            fail ("after reopening, " + juce::String (bypassedAfter) + " pedals are bypassed, not " + juce::String ((int) ids.size()));

        if (pedalsBefore == 0)
        {
            const auto through = render (*reopened, blocks);
            float worst = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < dry.getNumSamples(); ++i)
                    worst = std::max (worst, std::abs (through.getSample (ch, i) - dry.getSample (ch, i)));
            if (worst > 1.0e-5f)
                fail ("with every effect bypassed the sound isn't the source's (largest difference " + juce::String (worst) + ")");
        }

        if (! runLoudCheck())
            ok = false;

        if (! ok)
            return 8;
        say ("OK: " + juce::String ((int) effects.size()) + " built-in effects load, chain, move, bypass and reopen after "
             + args.patch.getFileName() + ", and none runs away");
        return 0;
    }

    if (args.checkOnly)
    {
        const double tail = processor.getEstimatedTailSeconds();
        say ("OK: " + args.patch.getFileName() + " loads (" + juce::String (processor.graph.getNodes().size()) + " nodes), tail "
             + (std::isinf (tail) ? juce::String ("unlimited (plays without input)") : juce::String (tail, 2) + " s"));
        return 0;
    }

    // --tail-check: stop where a host would -- when the input ends plus the
    // tail the plugin reports.
    const double inputEnd = std::max (midiEnd, input.getNumSamples() / (double) args.sampleRate);
    const double reportedTail = processor.getEstimatedTailSeconds();
    if (args.tailCheck)
    {
        juce::StringArray why;
        gallium::estimateTailSeconds (processor.graph, &why);
        for (auto& line : why)
            say ("  tail: " + line);

        if (std::isinf (reportedTail))
        {
            say (args.patch.getFileName() + ": reports an unlimited tail (it plays without input), so a host never cuts it off");
            return 0;
        }
        seconds = inputEnd + reportedTail;
    }

    const int total = juce::jmax (1, (int) std::ceil (seconds * args.sampleRate));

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
            while (nextEvent < midi.getNumEvents())
            {
                // The sample decides the block, not the time: rounding could
                // otherwise put an event on a block's edge a sample early.
                const auto& m = midi.getEventPointer (nextEvent)->message;
                const int position = (int) std::floor (m.getTimeStamp() * args.sampleRate) - start;
                if (position >= n) break;
                if (! m.isMetaEvent())
                    events.addEvent (m, juce::jmax (0, position));
                ++nextEvent;
            }

            transport.seconds = start / (double) args.sampleRate;
            transport.ppq = transport.seconds * transport.bpm / 60.0;
            if (args.rtCheck)
            {
                const gallium::rtcheck::AudioThreadScope audioThread;
                p.processBlock (block, events);
            }
            else
            {
                p.processBlock (block, events);
            }

            for (int c = 0; c < 2; ++c)
            {
                auto* d = block.getWritePointer (c);
                for (int i = 0; i < n; ++i)
                    if (! std::isfinite (d[i])) { ++nonFinite; d[i] = 0.0f; }
                out.copyFrom (c, start, block, c, 0, n);
            }

            if (args.rtCheck)
                std::this_thread::sleep_for (std::chrono::microseconds ((long long) (100000.0 * n / args.sampleRate))); // ~10x real time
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
    if (args.rtCheck)
    {
        if (! gallium::rtcheck::available())
        {
            std::cerr << "--rt-check only works on Linux\n";
            return 1;
        }

        // The audio thread plays (no faster than about 10x real time, so the
        // two threads really overlap) while this one acts like the host and
        // the editor: automation, state saves, graph rebuilds, Keep that.
        processor.getHeard().startListening();
        std::atomic<bool> done { false };
        std::thread audio ([&]
        {
            play (processor, out, nonFinite);
            done = true;
        });
        juce::Random rng (1);
        auto params = processor.getParameters();
        for (int i = 0; ! done; ++i)
        {
            if (params.size() > 0)
                params[rng.nextInt (params.size())]->setValueNotifyingHost (rng.nextFloat());
            if (i % 20 == 0)
            {
                juce::MemoryBlock state;
                processor.getStateInformation (state);
            }
            if (i % 50 == 25)
                processor.notifyGraphChanged();
            if (i % 40 == 5)
            {
                // Another take of whatever's been resampled, and Keep that's Play over the top.
                for (auto& linked : gallium::resample::findLinked (processor.graph))
                    ++linked.sampler->recordTake;
                processor.getRecordings().makeNow();
                const auto take = processor.getHeard().take();
                processor.getTakePlayer().play (take, { 0, take->getLength() });
            }
            if (i % 30 == 10)
            {
                // A new wave drawn, a sample (re)loaded -- each handed over
                // while the audio thread may be using the old one.
                for (auto& n : processor.graph.collectRunnableNodes())
                {
                    if (auto* osc = dynamic_cast<gallium::OscillatorNode*> (n.get()); osc != nullptr && osc->hasCustomWave())
                        osc->setCustomWave (osc->getCustomWave());
                    if (auto* sampler = dynamic_cast<gallium::SamplerNode*> (n.get()); sampler != nullptr && sampler->getSoundName().isNotEmpty())
                        sampler->setSound (juce::String (sampler->getSoundName()), sampler->isSoundInPack());
                }
            }
            std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }
        audio.join();
    }
    else
    {
        play (processor, out, nonFinite);
    }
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

    if (args.rtCheck)
    {
        const auto c = gallium::rtcheck::counts();
        if (c.allocations + c.frees + c.locks > 0)
        {
            std::cerr << args.patch.getFileName() << ": the audio thread made " << c.allocations << " allocations, "
                      << c.frees << " frees and " << c.locks << " mutex locks\n";
            gallium::rtcheck::printReport();
            return 5;
        }
        say (args.patch.getFileName() + ": no allocation, free or mutex lock on the audio thread");
    }

    if (args.tailCheck)
    {
        // The sound must be 60 dB below its peak by the time a host stops
        // (the end of this render), or the host would cut it off. Measured
        // without DC (a constant offset isn't something a cut-off can be
        // heard in), through a 5 Hz high-pass. That rings on for a while
        // after a low note stops, so only where there's still sound going in.
        juce::AudioBuffer<float> measured;
        measured.makeCopyOf (out);
        {
            const double k = std::exp (-2.0 * juce::MathConstants<double>::pi * 5.0 / args.sampleRate);
            for (int c = 0; c < 2; ++c)
            {
                auto* d = measured.getWritePointer (c);
                double x1 = 0.0, y1 = 0.0;
                for (int i = 0; i < total; ++i)
                {
                    const double y = k * (y1 + d[i] - x1);
                    x1 = d[i]; y1 = y;
                    d[i] = (float) y;
                }
            }
        }
        const float peak = measured.getMagnitude (0, total);
        const float quiet = peak * 0.001f;
        int lastLoud = -1;
        for (int i = total - 1; i >= 0 && lastLoud < 0; --i)
            for (int c = 0; c < 2; ++c)
                if (std::abs (measured.getSample (c, i)) > quiet && std::abs (out.getSample (c, i)) > quiet)
                    lastLoud = i;
        const int window = juce::jmin (total, juce::jmax (1, (int) (0.001 * args.sampleRate))); // the level where it stops
        const bool cutOff = juce::jmin (measured.getMagnitude (total - window, window), out.getMagnitude (total - window, window)) > quiet;
        const double soundedFor = juce::jmax (0.0, (lastLoud + 1) / (double) args.sampleRate - inputEnd);

        if (cutOff)
        {
            std::cerr << args.patch.getFileName() << ": reported tail " << juce::String (reportedTail, 2)
                      << " s is too short: still within 60 dB of its peak when a host would stop\n";
            return 6;
        }
        say (args.patch.getFileName() + ": reported tail " + juce::String (reportedTail, 2) + " s, sound fell 60 dB below its peak "
             + juce::String (soundedFor, 2) + " s after the input ended");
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

    if (processor.getRunaways() > 0)
        std::cerr << "warning: a feedback loop ran away in this patch, and was silenced\n";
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
