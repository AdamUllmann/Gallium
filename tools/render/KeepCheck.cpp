#include <JuceHeader.h>

#include "KeepCheck.h"
#include "HeardLately.h"

#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <thread>

using namespace gallium;

namespace
{
    constexpr double rate = 48000.0;
    using Range = juce::Range<juce::int64>;

    bool ok = true;
    void expect (bool condition, const juce::String& what)
    {
        if (! condition)
        {
            std::cerr << "keep check: " << what << "\n";
            ok = false;
        }
    }

    juce::int64 seconds (double s) { return (juce::int64) std::llround (s * rate); }

    /** Never the same twice, and never quiet: what frame this is can be told from it. */
    float sampleAt (juce::int64 frame, int side)
    {
        const auto x = (juce::uint32) frame * 2654435761u ^ (side == 0 ? 0u : 0x9e3779b9u);
        return 0.2f + 0.6f * (float) ((x ^ (x >> 15)) & 0xffff) / 65536.0f;
    }

    /** The host: sends blocks of odd sizes, some of them silent, with keys in between. */
    struct Host
    {
        HeardLately heard;
        juce::int64 at = 0;               // frames sent
        std::vector<juce::int64> sounded; // which frames should be kept, in order
        juce::Random random { 7 };

        Host()
        {
            HeardLately::setLength (HeardLately::shortest);
            heard.prepare (rate);
            heard.startListening();
        }

        /** `level` 0: silence. Keys as (seconds from now, key, down). */
        struct Key { double after; int key; bool down; };
        void send (double length, bool loud, std::vector<Key> keys = {}, const std::function<float (juce::int64, int)>& sound = sampleAt)
        {
            const auto start = at, end = at + seconds (length);
            juce::int64 sinceDrained = 0;
            while (at < end)
            {
                const int n = (int) juce::jmin (end - at, (juce::int64) (1 + random.nextInt (1500)));
                juce::AudioBuffer<float> block (2, n);
                for (int side = 0; side < 2; ++side)
                    for (int i = 0; i < n; ++i)
                        block.setSample (side, i, loud ? sound (at + i, side) : 0.0f);
                juce::MidiBuffer midi;
                for (const auto& k : keys)
                    if (const auto when = start + seconds (k.after); when >= at && when < at + n)
                        midi.addEvent (k.down ? juce::MidiMessage::noteOn (1, k.key, 0.8f) : juce::MidiMessage::noteOff (1, k.key), (int) (when - at));
                heard.write (block, midi, {});
                at += n;
                sinceDrained += n;
                if (sinceDrained > seconds (3.0)) // it's never this far behind in real time
                {
                    heard.take();
                    sinceDrained = 0;
                }
            }
        }
    };

    bool same (const HeardLately::Take& take, juce::int64 from, juce::int64 length, juce::int64 frame)
    {
        juce::AudioBuffer<float> read (2, 10007);
        for (juce::int64 done = 0; done < length; done += read.getNumSamples())
        {
            const int n = (int) juce::jmin (length - done, (juce::int64) read.getNumSamples());
            if (! take.read (from + done, n, read.getWritePointer (0), read.getWritePointer (1)))
                return false;
            for (int side = 0; side < 2; ++side)
                for (int i = 0; i < n; ++i)
                    if (! juce::exactlyEqual (read.getSample (side, i), sampleAt (frame + done + i, side)))
                        return false;
        }
        return true;
    }

    /** Those that weren't there before (another Gallium may be running). Only Windows has one that's in use. */
    juce::Array<juce::File> temporaryFiles (const juce::Array<juce::File>& before = {})
    {
        auto files = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Gallium").findChildFiles (juce::File::findFiles, false, "heard-*.tmp");
        files.removeIf ([&before] (const auto& f) { return before.contains (f); });
        return files;
    }

    void rememberingAndLengths()
    {
        // Everything, up to the length, and the newest of it.
        Host host;
        host.send (12.0, true);
        auto take = host.heard.take();
        expect (take->getLength() == host.at && same (*take, 0, host.at, 0), "it isn't all there");

        host.send (40.0, true);
        const auto later = host.heard.take();
        expect (later->getLength() == seconds (30.0) && same (*later, 0, seconds (30.0), host.at - seconds (30.0)), "not the last 30 seconds");
        expect (take->getLength() == seconds (12.0) && same (*take, 0, seconds (12.0), 0), "a take changed after it was taken");

        // Longer from here on, and shorter again.
        host.heard.setLength (60.0);
        host.send (45.0, true);
        take = host.heard.take();
        expect (take->getLength() == seconds (60.0) && same (*take, 0, seconds (60.0), host.at - seconds (60.0)), "not the last minute");
        host.heard.setLength (1.0); // no less than 30 seconds
        take = host.heard.take();
        expect (take->getLength() == seconds (30.0) && same (*take, 0, seconds (30.0), host.at - seconds (30.0)), "not the last 30 seconds again");

        // What was heard at another rate is forgotten.
        host.heard.prepare (rate);
        expect (host.heard.take()->getLength() == seconds (30.0), "forgotten at the same rate");
        host.heard.prepare (44100.0);
        expect (host.heard.take()->getLength() == 0, "kept at another rate");
    }

    void onDisk()
    {
        const auto others = temporaryFiles();
        std::shared_ptr<const HeardLately::Take> take, last;
        juce::int64 takenAt = 0;
        {
            Host host;
            host.send (5.0, true); // in memory
            host.heard.setLength (180.0);
            host.send (170.0, true);
            expect (host.heard.getFileSize() > seconds (160.0) * 8, "a long one isn't in a file");
            take = host.heard.take();
            takenAt = host.at;
            expect (take->getLength() == host.at && same (*take, 0, host.at, 0), "it isn't all there, from the file");

            // Its places in the file are used again, but not while something holds on to them.
            host.send (200.0, true);
            last = host.heard.take();
            expect (last->getLength() == seconds (180.0) && same (*last, 0, seconds (180.0), host.at - seconds (180.0)), "not the last three minutes");
            expect (same (*take, 0, takenAt, 0), "a take in the file was written over");
            take = nullptr;
            host.send (400.0, true);
            expect (host.heard.getFileSize() < seconds (400.0) * 8, "the file keeps growing: " + juce::File::descriptionOfSizeInBytes (host.heard.getFileSize()));
        }
        {
            // Short enough for memory again: it goes, once nothing's left in it. The length is every Gallium's.
            Host one, other;
            HeardLately::setLength (180.0);
            one.send (20.0, true);
            other.send (20.0, true);
            expect (one.heard.getFileSize() > 0 && other.heard.getFileSize() > 0, "the length isn't for every Gallium");
            other.heard.setLength (30.0);
            one.send (20.0, true);
            const auto short1 = one.heard.take();
            expect (one.heard.getFileSize() == 0 && short1->getLength() == seconds (30.0) && same (*short1, 0, seconds (30.0), one.at - seconds (30.0)), "a shorter length lost some of it");
        }
        expect (last->getLength() == seconds (180.0) && same (*last, seconds (100.0), 1000, takenAt + seconds (200.0 - 80.0)),
                "a take didn't outlast what it was from");
        last = nullptr;
        expect (temporaryFiles (others).isEmpty(), "the temporary file is still there");
    }

    void silence()
    {
        Host host;
        host.send (3.0, false);
        expect (host.heard.take()->getLength() == 0, "silence is kept");

        // Half a second of silence stays; five are cut to one. What breaks it starts whole.
        host.send (1.0, true);
        host.send (0.5, false);
        host.send (1.0, true);
        host.send (5.0, false);
        const auto third = host.at;
        host.send (1.0, true, { { 0.0, 50, true } });
        const auto take = host.heard.take();
        expect (std::abs (take->getLength() - seconds (4.5)) < 1000, "wrong length with silence left out: " + juce::String (take->getLength()));
        expect (take->getGaps().size() == 1, "wrong number of gaps");

        const auto& pieces = take->getPieces();
        expect (pieces.size() == 2, "wrong number of pieces in silence: " + juce::String ((int) pieces.size()));
        if (pieces.size() == 2)
        {
            expect (pieces[1].keys == std::vector<int> { 50 } && same (*take, pieces[1].range.getStart(), seconds (0.9), third), "a key that ends a silence doesn't start with its sound");
            expect (std::abs (pieces[0].range.getLength() - seconds (2.5)) < 1000, "a piece doesn't end where it goes quiet, but after " + juce::String ((double) pieces[0].range.getLength() / rate) + " s");
        }
        const auto apart = (take->timeAt (take->getLength() - 1) - take->timeAt (0)).inSeconds();
        expect (std::abs (apart) < 5.0, "the time of day is wrong");

        // A NaN isn't sound, and doesn't get out.
        host.send (0.1, true, {}, [] (juce::int64 frame, int) { return frame % 7 == 0 ? std::numeric_limits<float>::quiet_NaN() : 0.5f; });
        const auto after = host.heard.take();
        juce::AudioBuffer<float> read (2, (int) seconds (0.1));
        after->read (after->getLength() - read.getNumSamples(), read.getNumSamples(), read.getWritePointer (0), read.getWritePointer (1));
        for (int i = 0; i < read.getNumSamples(); ++i)
            if (! std::isfinite (read.getSample (0, i)))
            {
                expect (false, "a NaN got in");
                break;
            }
    }

    void pieces()
    {
        Host host;
        host.send (6.0, true, { { 0.0, 48, true }, { 0.45, 48, false }, { 0.5, 53, true },              // one after another
                                { 1.0, 60, true }, { 1.01, 67, true }, { 1.02, 64, true },              // over the last: a chord
                                { 1.1, 53, false }, { 2.0, 60, false }, { 2.0, 64, false }, { 2.0, 67, false },
                                { 3.0, 41, true } });                                                    // still down at the end
        const auto take = host.heard.take();
        const auto& found = take->getPieces();

        struct Expected { double start, end; std::vector<int> keys; };
        const Expected expected[] = { { 0.0, 0.5, { 48 } }, { 0.5, 1.0, { 53 } }, { 1.0, 3.0, { 60, 64, 67 } }, { 3.0, 6.0, { 41 } } };
        expect (found.size() == std::size (expected), "wrong number of pieces: " + juce::String ((int) found.size()));
        for (size_t i = 0; i < juce::jmin (found.size(), std::size (expected)); ++i)
            expect (found[i].range == Range (seconds (expected[i].start), seconds (expected[i].end)) && found[i].keys == expected[i].keys, "piece " + juce::String ((int) i) + " is wrong");

        const auto key = [&take] (double from, double to) { return take->keyFor ({ seconds (from), seconds (to) }); };
        expect (key (0.5, 1.0) == 53 && key (1.0, 3.0) == 60, "the wrong key for a piece");
        expect (key (0.6, 1.5) == 53 && key (4.0, 5.0) == 41, "the wrong key for part of a note");
        expect (key (2.5, 3.5) == 41, "the wrong key for what starts before a note");
        expect (key (2.2, 2.8) == -1, "a key for a stretch with none");
    }

    void sounds()
    {
        Host host;
        host.send (4.0, true);
        host.send (0.5, false);
        host.send (1.0, true);
        const auto take = host.heard.take();

        // Cut in the middle of a sound: whole but for a few milliseconds at each end.
        const Range cut (seconds (1.0), seconds (3.0));
        const auto sound = take->getSound (cut);
        expect (sound != nullptr && sound->recording && sound->numFrames == seconds (2.0) && sound->numChannels == 2, "no sound for a stretch");
        if (sound != nullptr)
        {
            const auto* left = sound->buffer.getReadPointer (0);
            const int in = 48, out = 240, n = sound->numFrames;
            expect (std::abs (left[0]) < 0.01f && std::abs (left[n - 1]) < 0.01f, "a cut clicks");
            bool whole = true;
            for (int i = in; i < n - out; ++i)
                whole = whole && juce::exactlyEqual (left[i], sampleAt (seconds (1.0) + i, 0));
            expect (whole, "a stretch isn't what was heard");
        }

        // To the end of a sound: nothing to fade.
        const auto end = take->getSound ({ seconds (3.0), seconds (4.2) });
        expect (end != nullptr && juce::exactlyEqual (end->buffer.getSample (0, (int) seconds (1.0) - 1), sampleAt (seconds (4.0) - 1, 0)), "a sound that ends by itself is faded");
        expect (take->getSound ({ 5, 5 }) == nullptr && take->getSound ({ take->getLength() + 5, take->getLength() + 50 }) == nullptr, "a sound from nothing");

        // The same as a file.
        const auto file = juce::File::createTempFile (".wav");
        expect (take->writeWav (cut, file), "couldn't write a WAV file");
        juce::WavAudioFormat wav;
        const std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (new juce::FileInputStream (file), true));
        expect (reader != nullptr && reader->lengthInSamples == cut.getLength() && reader->bitsPerSample == 24 && juce::exactlyEqual (reader->sampleRate, rate), "the WAV file is wrong");
        if (reader != nullptr && sound != nullptr)
        {
            juce::AudioBuffer<float> read (2, sound->numFrames);
            reader->read (&read, 0, sound->numFrames, 0, true, true);
            float most = 0.0f;
            for (int i = 0; i < sound->numFrames; ++i)
                most = juce::jmax (most, std::abs (read.getSample (1, i) - sound->buffer.getSample (1, i)));
            expect (most < 1.0e-6f, "the WAV file isn't what was heard");
        }
        expect (! take->writeWav (cut, file.getChildFile ("in a file.wav")), "wrote where it can't");
        file.deleteFile();

        // The same on both sides: one channel.
        Host mono;
        mono.send (1.0, true, {}, [] (juce::int64 frame, int) { return sampleAt (frame, 0); });
        const auto one = mono.heard.take()->getSound ({ 0, seconds (1.0) });
        expect (one != nullptr && one->numChannels == 1, "the same on both sides is saved twice");

        // How loud it is, to draw it.
        const auto all = take->peak ({ 0, take->getLength() });
        expect (all.getEnd() > 0.79f && all.getEnd() < 0.8f && all.getStart() >= 0.0f, "wrong peaks");
        expect (take->peak ({ seconds (4.1), seconds (4.4) }).getEnd() < 0.001f, "silence isn't drawn as silence");
    }

    void playing()
    {
        Host host;
        host.send (4.0, true);
        const auto take = host.heard.take();
        const auto sound = take->getSound ({ seconds (1.0), seconds (3.0) });

        TakePlayer player;
        juce::AudioBuffer<float> out (2, 480);
        out.clear();
        player.addTo (out);
        expect (player.getPosition() == -1 && out.getMagnitude (0, 480) <= 0.0f, "it plays by itself");

        // On top of what's there, in real time (if a little fast).
        player.play (take, { seconds (1.0), seconds (3.0) });
        bool same = true;
        juce::int64 at = 0;
        for (; player.getPosition() >= 0 && at < seconds (4.0); at += 480)
        {
            out.clear();
            for (int side = 0; side < 2; ++side)
                juce::FloatVectorOperations::fill (out.getWritePointer (side), 0.25f, 480);
            player.addTo (out);
            for (int i = 0; i < 480 && at + i < sound->numFrames; ++i)
                same = same && std::abs (out.getSample (1, i) - 0.25f - sound->buffer.getSample (1, (int) at + i)) < 1.0e-6f;
            juce::Thread::sleep (3);
        }
        expect (same, "it doesn't play what was heard");
        expect (std::abs (at - seconds (2.0)) <= 960, "it doesn't end where it should: " + juce::String (at));

        // Stopped, or another started: it fades out, and that's the end of it.
        player.play (take, { 0, seconds (4.0) });
        player.addTo (out);
        player.stop();
        expect (player.getPosition() == -1, "it's still playing");
        out.clear();
        player.addTo (out);
        expect (out.getMagnitude (0, 100) > 0.1f && out.getMagnitude (240, 240) <= 0.0f, "it doesn't fade out");
        player.play (take, { 0, seconds (4.0) });
        player.play (take, { seconds (2.0), seconds (4.0) });
        expect (player.getPosition() == seconds (2.0), "the second one isn't playing");
        for (int i = 0; i < 4; ++i)
            player.addTo (out);
        out.clear();
        player.addTo (out);
        expect (std::abs (out.getSample (0, 7) - sampleAt (seconds (2.0) + 4 * 480 + 7, 0)) < 1.0e-6f, "the first one is still playing");
    }

    /** All of it at once, as in a DAW: for the thread sanitizer. */
    void together()
    {
        HeardLately heard;
        TakePlayer player;
        heard.prepare (rate);
        std::atomic<bool> stop { false };
        std::thread audio ([&]
        {
            juce::int64 at = 0;
            while (! stop)
            {
                juce::AudioBuffer<float> block (2, 512);
                for (int side = 0; side < 2; ++side)
                    for (int i = 0; i < 512; ++i)
                        block.setSample (side, i, sampleAt (at + i, side));
                juce::MidiBuffer midi;
                if (at % (512 * 40) == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 40 + (int) (at / (512 * 40)) % 20, 0.8f), 100);
                heard.write (block, midi, {});
                player.addTo (block);
                at += 512;
                juce::Thread::sleep (1);
            }
        });
        heard.startListening();
        for (int i = 0; i < 60; ++i)
        {
            juce::Thread::sleep (10);
            heard.setLength (i % 20 < 10 ? 30.0 : 600.0);
            const auto take = heard.take();
            if (take->getLength() > 0 && i % 5 == 0)
                player.play (take, { take->getLength() / 2, take->getLength() });
            if (i % 7 == 0)
                player.stop();
            player.getPosition();
        }
        stop = true;
        audio.join();
        const auto take = heard.take();
        expect (take->getLength() > seconds (1.0) && take->getPieces().size() > 2, "nothing was heard with everything running");
    }
}

bool checkKeepThat()
{
    ok = true;
    rememberingAndLengths();
    onDisk();
    silence();
    pieces();
    sounds();
    playing();
    together();
    return ok;
}
