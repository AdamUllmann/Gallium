#include <JuceHeader.h>

#include "SoundsCheck.h"
#include "PluginProcessor.h"
#include "Editor/Settings.h"
#include "Graph/PackLibrary.h"
#include "Graph/PatchLibrary.h"
#include "Graph/Recordings.h"
#include "Graph/Resample.h"
#include "Graph/Sounds.h"
#include "Graph/WavetableLibrary.h"
#include "Nodes/SamplerNode.h"

#include <cmath>
#include <iostream>
#include <map>

namespace packs = gallium::packs;
namespace sounds = gallium::sounds;
namespace recordings = gallium::recordings;

namespace
{
    constexpr double rate = 48000.0;
    constexpr int block = 512;

    bool ok = true;
    void expect (bool condition, const juce::String& what)
    {
        if (! condition)
        {
            std::cerr << "sounds check: " << what << "\n";
            ok = false;
        }
    }

    juce::File temp, elsewhere, patchesFolder, soundsFolder, packsFolder;

    juce::MemoryBlock bytes (const juce::File& f) { juce::MemoryBlock b; f.loadFileAsData (b); return b; }

    /** Every file the user has, here: none of them may change or go. */
    std::map<juce::String, juce::MemoryBlock> theirs;
    void watch (const juce::File& f) { theirs[f.getFullPathName()] = bytes (f); }
    void watchSounds()
    {
        for (const auto& f : soundsFolder.findChildFiles (juce::File::findFiles, true))
            if (theirs.count (f.getFullPathName()) == 0)
                watch (f);
    }
    void checkTheirs (const juce::String& after)
    {
        for (const auto& [path, data] : theirs)
            expect (bytes (juce::File (path)) == data, after + ": " + path + " was changed or deleted");
        watchSounds();
    }
    /** The user deletes or changes one themselves. */
    void deleteTheirs (const juce::File& f) { theirs.erase (f.getFullPathName()); f.deleteFile(); }

    /** A WAV file of a steady tone. */
    juce::File writeTone (const juce::File& file, double hz, int length = 24000, int channels = 1)
    {
        juce::AudioBuffer<float> tone (channels, length);
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < length; ++i)
                tone.setSample (ch, i, 0.5f * (float) std::sin (i * juce::MathConstants<double>::twoPi * hz * (ch + 1) / rate));
        const auto writer = recordings::newWav (file, rate, channels, false);
        writer->writeFromAudioSampleBuffer (tone, 0, length);
        return file;
    }

    juce::String quoted (const juce::String& s) { return juce::JSON::toString (juce::var (s)); }

    /** A patch file with one Sampler, playing as it opens. */
    juce::String patchWith (const juce::String& properties, int version = 9, const juce::String& more = {})
    {
        return "{ \"format\": \"gallium-project\", \"version\": " + juce::String (version) + ", \"name\": \"Tone\", \"graphs\": {}, " + more
             + "\"root\": { \"id\": \"main\", \"name\": \"Tone\", \"nodes\": ["
               " { \"id\": \"tone\", \"type\": \"Sampler\", \"x\": 25000, \"y\": 25000, \"properties\": { " + properties + ", \"loop\": true, \"playonload\": true } },"
               " { \"id\": \"out\", \"type\": \"AudioOutput\", \"x\": 25400, \"y\": 25000 } ],"
               " \"connections\": [ { \"from\": \"tone.Left\", \"to\": \"out.Left\" }, { \"from\": \"tone.Right\", \"to\": \"out.Right\" } ], \"macros\": [] } }";
    }

    //==========================================================================
    juce::AudioBuffer<float> play (GalliumAudioProcessor& p, int length = 24000)
    {
        p.setPlayConfigDetails (2, 2, rate, block);
        p.prepareToPlay (rate, block);
        juce::AudioBuffer<float> all (2, length);
        all.clear();
        for (int at = 0; at < length; at += block)
        {
            juce::AudioBuffer<float> piece (all.getArrayOfWritePointers(), 2, at, juce::jmin (block, length - at));
            juce::MidiBuffer none;
            p.processBlock (piece, none);
        }
        return all;
    }

    std::unique_ptr<GalliumAudioProcessor> openState (const juce::String& state)
    {
        auto p = std::make_unique<GalliumAudioProcessor>();
        juce::MemoryBlock data;
        juce::MemoryOutputStream (data, false).writeString (state);
        p->setStateInformation (data.getData(), (int) data.getSize());
        expect (p->getUnopenedStateReason().isEmpty(), "a project won't open: " + p->getUnopenedStateReason());
        return p;
    }

    juce::String saveState (GalliumAudioProcessor& p)
    {
        juce::MemoryBlock data;
        p.getStateInformation (data);
        return juce::MemoryInputStream (data, false).readString();
    }

    juce::AudioBuffer<float> playState (const juce::String& state) { return play (*openState (state)); }

    /** A patch opened as Load does, outside a host. */
    struct Opened
    {
        gallium::NodeGraph graph;
        gallium::Project project { graph };

        explicit Opened (const juce::File& file) { take (gallium::Project::loadFile (file)); }
        Opened (const juce::String& text, const juce::File& folder) { take (gallium::Project::load (text, folder)); }

        void take (gallium::Project::LoadResult loaded)
        {
            expect (loaded.success, "a patch won't open: " + loaded.error);
            if (! loaded.success)
                return;
            for (auto& n : loaded.root->getNodes())  graph.addNode (n);
            for (auto& m : loaded.root->getMacros()) graph.addMacro (m);
            graph.voiceBoxes = loaded.root->voiceBoxes;
            project.adopt (loaded);
        }

        gallium::SamplerNode& sampler (const juce::String& id = "tone") { return dynamic_cast<gallium::SamplerNode&> (*graph.findNode (id)); }

        juce::String save (const juce::File& file, bool shouldWork = true)
        {
            juce::String error;
            juce::StringArray problems;
            expect (project.saveProject (file, error, problems), "a patch couldn't be saved: " + error);
            expect (problems.isEmpty() == shouldWork, shouldWork ? "saving said: " + problems.joinIntoString (" ") : juce::String ("saving didn't say that a sound couldn't be copied"));
            return file.loadFileAsString();
        }

        juce::AudioBuffer<float> play() { return playState (project.toHostStateText()); }
    };

    double levelOf (const juce::AudioBuffer<float>& a) { return juce::Decibels::gainToDecibels (a.getMagnitude (0, a.getNumSamples()), -200.0f); }

    /** How far apart two are, in dB. */
    double apart (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        float most = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < juce::jmin (a.getNumSamples(), b.getNumSamples()); ++i)
                most = std::max (most, std::abs (a.getSample (ch, i) - b.getSample (ch, i)));
        return juce::Decibels::gainToDecibels (most, -200.0f);
    }
    bool same (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) { return apart (a, b) < -120.0 && levelOf (a) > -30.0; }

    juce::StringArray inSounds() { return sounds::namesInFolder (sounds::Kind::sound); }

    //==========================================================================
    void oldPatches()
    {
        // A patch from 0.1.0 to 0.1.4, with the full path of a file.
        const auto a = writeTone (elsewhere.getChildFile ("Tone A.wav"), 440.0);
        watch (a);
        const auto old = patchWith ("\"file\": " + quoted (a.getFullPathName()), 1);
        const auto before = playState (old);
        expect (levelOf (before) > -10.0, "an old patch's sample is silent");

        // In a host's project the file itself comes along, whatever happens to it.
        juce::String state;
        {
            auto p = openState (old);
            state = saveState (*p);
            expect (state.contains ("\"file\": \"Tone A.wav|") && state.contains ("\"sounds\"") && state.contains ("\"data\""), "a host's project doesn't hold the sample");
            expect (! state.contains (elsewhere.getFileName()), "a host's project still says where the file was");
            expect ((int) juce::JSON::parse (state)["version"] == 10, "a host's project with a sample in it isn't version 10");
            expect (soundsFolder.exists() == false, "a sound was copied before anything was saved");
        }
        const auto hidden = a.getSiblingFile ("moved away.wav");
        a.moveFileTo (hidden);
        expect (same (before, playState (state)), "without the file, a project lost its sample");
        {
            // Saved again by a Gallium that only ever had the project.
            auto p = openState (state);
            const auto again = saveState (*p);
            expect (again == state, "a project isn't saved as it was opened");
        }
        // Written out some other way than Gallium does, it's the same project.
        expect (same (before, playState (juce::JSON::toString (juce::JSON::parse (state)))), "a project that isn't written as Gallium writes it lost its sample");
        {
            Opened missing (old, {});
            expect (missing.sampler().isMissing() && missing.project.getMissingSounds() == juce::StringArray { "Tone A.wav" }, "a missing file isn't noticed");
            expect (levelOf (missing.play()) < -100.0, "a missing file makes a sound");
            expect (missing.save (patchesFolder.getChildFile ("Missing.json")).contains (juce::JSON::toString (juce::var (a.getFullPathName()))), "a missing file's path was lost");
            // A file of that name in the Sounds folder could be any sound, but one beside the patch isn't.
            const auto other = writeTone (soundsFolder.getChildFile ("Tone A.wav"), 1000.0);
            expect (Opened (old, {}).sampler().isMissing(), "another sound with its name was taken for a missing file");
            other.deleteFile();
            const auto folder = temp.getChildFile ("With its sound");
            hidden.copyFileTo ((folder.createDirectory(), folder.getChildFile ("Tone A.wav")));
            expect (same (before, Opened (old, folder).play()), "a file beside the patch isn't found");
            const auto windows = patchWith (R"("file": "D:\\Drums\\Tone A.wav")", 1);
            expect (same (before, Opened (windows, folder).play()) && Opened (windows, {}).sampler().isMissing(), "a file from a Windows computer isn't found beside the patch");
        }
        hidden.moveFileTo (a);

        // Saved as a patch: the file's copied, and named.
        const auto file = patchesFolder.getChildFile ("Tone.json");
        {
            Opened patch (old, {});
            const auto text = patch.save (file);
            expect (text.contains ("\"file\": \"Tone A.wav\"") && ! text.contains ("\"sounds\"") && ! text.contains ("|") && text.length() < 4000, "a saved patch doesn't just name its sample:\n" + text);
            expect ((int) juce::JSON::parse (text)["version"] == 10, "a patch that names a file isn't version 10");
            expect (inSounds() == juce::StringArray { "Tone A.wav" } && bytes (soundsFolder.getChildFile ("Tone A.wav")) == bytes (a), "the sample wasn't copied to the Sounds folder as it is");
            expect (same (before, patch.play()), "saving a patch changed it");
            patch.save (file);
            patch.save (patchesFolder.getChildFile ("Tone again.json"));
            expect (inSounds().size() == 1, "saving again copied the sample again: " + inSounds().joinIntoString (", "));
        }
        expect (same (before, Opened (file).play()), "opened again, a saved patch sounds different");
        expect (same (before, Opened (patchesFolder.getChildFile ("Tone/project.json")).play()), "the copy in a folder sounds different");
        a.moveFileTo (hidden);
        expect (same (before, Opened (file).play()), "without the first file, a saved patch lost its sample");
        hidden.moveFileTo (a);
        checkTheirs ("old patches");
    }

    void sameName()
    {
        // Another sound with a name that's taken.
        const auto b = writeTone (elsewhere.getChildFile ("Others/Tone A.wav"), 550.0);
        watch (b);
        const auto patchB = patchesFolder.getChildFile ("Tone B.json");
        const auto text = patchWith ("\"file\": " + quoted (b.getFullPathName()));
        const auto soundsLikeB = playState (text);
        Opened opened (text, {});
        expect (opened.save (patchB).contains ("\"file\": \"Tone A 2.wav\""), "a second sound with one name doesn't get a name of its own");
        expect (same (soundsLikeB, Opened (patchB).play()), "a second sound with one name isn't the one that plays");
        expect (apart (soundsLikeB, Opened (patchesFolder.getChildFile ("Tone.json")).play()) > -20.0, "the first patch plays the second one's sound");
        opened.save (patchB);
        expect (inSounds() == juce::StringArray { "Tone A 2.wav", "Tone A.wav" } || inSounds() == juce::StringArray { "Tone A.wav", "Tone A 2.wav" }, "saved again, there's another: " + inSounds().joinIntoString (", "));

        // Both in one patch, and in a host's project.
        const auto both = patchWith ("\"file\": " + quoted (b.getFullPathName())).replace ("\"nodes\": [", "\"nodes\": [ { \"id\": \"other\", \"type\": \"Sampler\", \"properties\": { \"file\": "
                              + quoted (elsewhere.getChildFile ("Tone A.wav").getFullPathName()) + " } },");
        Opened two (both, {});
        const auto state = two.project.toHostStateText();
        const auto readable = two.save (patchesFolder.getChildFile ("Both.json"));
        expect (readable.contains ("\"Tone A.wav\"") && readable.contains ("\"Tone A 2.wav\""), "two sounds with one name were mixed up:\n" + readable);
        auto p = openState (state);
        expect (same (soundsLikeB, play (*p)), "in a project, two sounds with one name were mixed up");

        // The text view: names, or paths where a name wouldn't do, and back.
        auto graph = gallium::serializeGraphToRead (two.graph);
        const auto wasRead = juce::JSON::toString (graph);
        const auto shown = sounds::makeReadable (graph);
        const auto view = juce::JSON::toString (graph);
        expect (! view.contains ("|") && view.contains ("\"Tone A.wav\"") && view.contains ("\"Tone A 2.wav\""), "the text view doesn't show names:\n" + view);
        auto edited = juce::JSON::parse (view);
        std::vector<sounds::Held> held;
        sounds::resolve (edited, {}, held, shown);
        expect (juce::JSON::toString (edited) == wasRead, "the text view's own text means something else:\n" + juce::JSON::toString (edited));
        checkTheirs ("two sounds with one name");
    }

    void byHand()
    {
        // Written by hand: a name, whatever its capitals; in a folder; beside the patch.
        const auto low = writeTone (soundsFolder.getChildFile ("Drums/Low Tom.wav"), 90.0);
        watch (low);
        const auto folder = temp.getChildFile ("By hand");
        const auto patch = folder.getChildFile ("Mine.json");
        patch.create();
        const auto opens = [&] (const juce::String& name) { return Opened (patchWith ("\"File\": " + quoted (name), 10), folder).play(); };
        const auto tom = opens ("Drums/Low Tom.wav");
        expect (levelOf (tom) > -10.0 && same (tom, opens ("drums/low tom.WAV")) && same (tom, opens ("Drums\\Low Tom.wav")), "a sound in a folder isn't found by its name");

        watch (writeTone (folder.getChildFile ("Sounds/Tone A.wav"), 700.0));
        const auto inside = opens ("Tone A.wav");
        watch (writeTone (folder.getChildFile ("Tone A.wav"), 800.0));
        const auto beside = opens ("Tone A.wav");
        expect (levelOf (inside) > -10.0 && levelOf (beside) > -10.0 && apart (inside, beside) > -20.0, "sounds beside the patch, or in a Sounds folder there, don't come first");

        // Saved where it was, it's there already. Saved elsewhere, it's copied.
        const auto countBefore = inSounds().size();
        Opened mine (patchWith ("\"file\": \"Tone A.wav\"", 10), folder);
        expect (mine.save (patch).contains ("\"file\": \"Tone A.wav\"") && inSounds().size() == countBefore, "a sound beside its patch was copied");
        const auto away = patchesFolder.getChildFile ("Mine.json");
        expect (mine.save (away).contains ("\"file\": \"Tone A 3.wav\"") && same (beside, Opened (away).play()), "saved elsewhere, a patch lost the sound that was beside it");

        // Not a way to read anything else.
        temp.getChildFile ("Secret.wav").deleteFile();
        writeTone (temp.getChildFile ("Secret.wav"), 300.0);
        for (const auto* name : { "../Secret.wav", "..\\Secret.wav", "Drums/../../Secret.wav", "./../Secret.wav", "", ".", "..", "/", "Drums", "Drums/" })
            expect (levelOf (opens (name)) < -100.0, "\"" + juce::String (name) + "\" makes a sound");
        checkTheirs ("patches written by hand");
    }

    void oddNames()
    {
        // Names other systems won't have, and long ones, and other alphabets.
        juce::StringArray names { juce::String (juce::CharPointer_UTF8 ("\xe3\x82\xad\xe3\x83\x83\xe3\x82\xaf \xc3\xa9.wav")), "Kick #3, C# (final).wav", juce::String::repeatedString ("long ", 40) + ".wav", "no type", "name|0123456789abcdef.wav" };
       #if ! JUCE_WINDOWS
        names.addArray ({ "kick 10:30?.wav", "CON.wav", "ends in a dot..wav", ".hidden.wav", "a\\b.wav" });
       #endif
        double hz = 200.0;
        for (const auto& name : names)
        {
            const auto source = writeTone (elsewhere.getChildFile ("Odd").getChildFile ("x.wav"), hz += 37.0);
            const auto file = source.getSiblingFile (name);
            if (! source.moveFileTo (file))
                continue; // this system won't have it either
            watch (file);
            const auto text = patchWith ("\"file\": " + quoted (file.getFullPathName()));
            const auto before = playState (text);
            const auto patch = patchesFolder.getChildFile ("Odd.json");
            Opened opened (text, {});
            opened.save (patch);
            const auto called = juce::JSON::parse (patch.loadFileAsString())["root"]["nodes"][0]["properties"]["file"].toString();
            expect (! called.containsAnyOf ("<>:\"|?*") && ! called.startsWithChar ('.') && soundsFolder.getChildFile (called).existsAsFile(), "\"" + name + "\" was copied as \"" + called + "\"");
            expect (same (before, Opened (patch).play()), "a sound called \"" + name + "\" isn't found again");
            expect (same (before, playState (opened.project.toHostStateText())), "a sound called \"" + name + "\" is lost in a project");
        }
        checkTheirs ("odd names");
    }

    void cantCopy()
    {
        // No Sounds folder, because something's in the way.
        const auto file = writeTone (elsewhere.getChildFile ("Nowhere.wav"), 350.0);
        watch (file);
        const auto text = patchWith ("\"file\": " + quoted (file.getFullPathName()));
        const auto before = playState (text);
        const auto blocked = temp.getChildFile ("Blocked");
        blocked.replaceWithText ("a file");
        sounds::setFolder (sounds::Kind::sound, blocked);
        const auto patch = patchesFolder.getChildFile ("Blocked.json");
        const auto saved = Opened (text, {}).save (patch, false);
        expect (saved.contains ("\"sounds\"") && blocked.loadFileAsString() == "a file", "a sound that can't be copied isn't in the patch instead");
        deleteTheirs (file);
        expect (same (before, Opened (patch).play()), "a sound inside a patch file is lost");
        sounds::setFolder (sounds::Kind::sound, soundsFolder);

        // With a folder again, it gets out.
        Opened again (patch);
        expect (! again.save (patch).contains ("\"sounds\"") && same (before, Opened (patch).play()), "a sound inside a patch file doesn't get a file of its own");
        checkTheirs ("a Sounds folder that can't be written to");
    }

    void changedFiles()
    {
        // The user changes a file while a patch is open: the patch and the
        // project stay as they are, and a saved patch has what it played.
        const auto file = writeTone (elsewhere.getChildFile ("Changing.wav"), 400.0);
        const auto text = patchWith ("\"file\": " + quoted (file.getFullPathName()));
        Opened opened (text, {});
        const auto before = opened.play();
        const auto state = opened.project.toHostStateText();
        writeTone (file, 900.0);
        watch (file);
        expect (same (before, opened.play()) && same (before, playState (state)), "a file that changed changed an open patch");
        const auto patch = patchesFolder.getChildFile ("Changing.json");
        opened.save (patch);
        expect (same (before, Opened (patch).play()), "saved after its file changed, a patch has the new one");
        // Loaded again on purpose, it's the new one.
        expect (opened.sampler().loadFile (file) && apart (before, opened.play()) > -20.0, "loading a changed file again gets the old one");
        opened.save (patch);
        expect (apart (before, Opened (patch).play()) > -20.0, "the changed file wasn't saved");
        checkTheirs ("a file that changed");
    }

    void undo()
    {
        const auto one = writeTone (elsewhere.getChildFile ("Undo one.wav"), 310.0), two = writeTone (elsewhere.getChildFile ("Undo two.wav"), 620.0);
        watch (two);
        auto p = openState (patchWith ("\"file\": " + quoted (one.getFullPathName())));
        const auto before = play (*p);
        p->undoHistory.observe (p->project.toUndoSnapshotText(), true, true);
        dynamic_cast<gallium::SamplerNode&> (*p->graph.findNode ("tone")).loadFile (two);
        p->undoHistory.observe (p->project.toUndoSnapshotText(), true, true);
        const auto after = playState (saveState (*p));
        one.deleteFile();
        auto current = p->undoHistory.getCurrent();
        expect (p->restoreUndoSnapshot (current, p->undoHistory.undo()), "undo failed");
        expect (same (before, playState (saveState (*p))), "undo doesn't bring back a sound whose file has gone");
        p->undoHistory.restored (p->project.toUndoSnapshotText());
        current = p->undoHistory.getCurrent();
        expect (p->restoreUndoSnapshot (current, p->undoHistory.redo()) && same (after, playState (saveState (*p))), "redo doesn't bring back a sound");
        checkTheirs ("undo");
    }

    void copies()
    {
        // Copied nodes and backups say where a file is, and hold what isn't in one.
       #if JUCE_WINDOWS
        const juce::String name = "Copied.wav";
       #else
        const juce::String name = "Copied \"} , \\ }.wav";
       #endif
        const auto file = writeTone (elsewhere.getChildFile (name), 333.0);
        const auto text = patchWith ("\"file\": " + quoted (file.getFullPathName()));
        juce::String small, whole;
        juce::AudioBuffer<float> before;
        {
            Opened opened (text, {});
            before = opened.play();
            small = gallium::Project::withSounds (opened.project.toUndoSnapshotText());
            expect (small.contains ("\"path\"") && ! small.contains ("\"data\""), "a backup holds a sound that's still in a file");
            file.moveFileTo (file.getSiblingFile ("Copied and moved.wav"));
            whole = gallium::Project::withSounds (opened.project.toUndoSnapshotText());
            expect (whole.contains ("\"data\"") && ! whole.contains ("\"path\""), "a backup doesn't hold a sound whose file has gone");
        }
        expect (same (before, Opened (whole, {}).play()), "a backup lost a sound");
        file.getSiblingFile ("Copied and moved.wav").moveFileTo (file);
        expect (same (before, Opened (small, {}).play()), "a backup doesn't find a sound's file");
        file.deleteFile();
        expect (Opened (small, {}).project.getMissingSounds().size() == 1, "a backup's missing sound isn't noticed");
        checkTheirs ("copies and backups");
    }

    void packSounds()
    {
        // A song made with a pack's sample outlives the pack.
        const auto pack = packsFolder.getChildFile ("Night Shift");
        const auto sample = writeTone (pack.getChildFile ("Samples/Bell.wav"), 1200.0);
        pack.getChildFile ("Bell.json").replaceWithText (patchWith (R"("packsample": "Night Shift/Samples/Bell.wav")", 5));
        juce::String state;
        juce::AudioBuffer<float> before;
        {
            Opened opened (pack.getChildFile ("Bell.json"));
            before = opened.play();
            state = opened.project.toHostStateText();
            const auto text = opened.save (patchesFolder.getChildFile ("Bell.json"));
            expect (levelOf (before) > -10.0 && text.contains (R"("packsample": "Night Shift/Samples/Bell.wav")"), "a pack's sample isn't saved as the pack's");
        }
        expect (packs::moveFolder (pack, temp.getChildFile ("Pack that's gone")), "a pack couldn't be moved away");
        expect (same (before, playState (state)), "without the pack, a song lost its sample");
        {
            Opened opened (state, {});
            const auto patch = patchesFolder.getChildFile ("Bell alone.json");
            expect (opened.save (patch).contains ("\"file\": \"Bell.wav\"") && same (before, Opened (patch).play()), "without the pack, its sample isn't saved with the patch");
        }
        expect (Opened (patchesFolder.getChildFile ("Bell.json")).project.getMissingSounds() == juce::StringArray { "Bell.wav" }, "a pack's missing sample isn't noticed");
        packs::moveFolder (temp.getChildFile ("Pack that's gone"), pack);

        // A pack somebody makes from patches that play their own sounds.
        const auto mine = packsFolder.getChildFile ("Mine");
        const auto full = writeTone (elsewhere.getChildFile ("Far away.wav"), 222.0);
        watch (full);
        mine.getChildFile ("Low/Named.json").create();
        mine.getChildFile ("Low/Named.json").replaceWithText (patchWith ("\"file\": \"Tone A.wav\"", 10));
        mine.getChildFile ("Low/Full.json").replaceWithText (patchWith ("\"file\": " + quoted (full.getFullPathName())));
        mine.getChildFile ("Low/Other pack.json").replaceWithText (patchWith (R"("packsample": "Night Shift/Samples/Bell.wav")", 5));
        mine.getChildFile ("Low/Gone.json").replaceWithText (patchWith ("\"file\": \"never there.wav\"", 10));
        std::map<juce::String, juce::AudioBuffer<float>> were;
        for (const auto* name : { "Named", "Full", "Other pack" })
            were[name] = Opened (mine.getChildFile ("Low").getChildFile (juce::String (name) + ".json")).play();
        const auto zip = temp.getChildFile ("Mine.galliumpack");
        juce::StringArray missing;
        for (const auto& p : packs::installed())
            if (p.name == "Mine")
                expect (packs::exportTo (p, zip, missing).wasOk() && missing == juce::StringArray { "never there.wav" }, "saving a pack doesn't say which sounds it's missing: " + missing.joinIntoString (", "));

        // On a computer with none of those.
        const auto otherPacks = temp.getChildFile ("Other computer/Packs"), otherSounds = temp.getChildFile ("Other computer/Sounds");
        packs::setFolder (otherPacks);
        sounds::setFolder (sounds::Kind::sound, otherSounds);
        const auto away = elsewhere.getSiblingFile ("Elsewhere, moved");
        elsewhere.moveFileTo (away);
        {
            packs::Unpacked unpacked (zip);
            expect (unpacked.getPacks().size() == 1 && unpacked.install (0).wasOk(), "a pack with sounds can't be added: " + unpacked.getError());
            for (const auto& [name, before2] : were)
                expect (same (before2, Opened (otherPacks.getChildFile ("Mine/Low").getChildFile (name + ".json")).play()), "in the pack, \"" + name + "\" lost its sound");
        }
        away.moveFileTo (elsewhere);
        packs::setFolder (packsFolder);
        sounds::setFolder (sounds::Kind::sound, soundsFolder);
        sample.getSiblingFile ("unused").deleteFile();
        checkTheirs ("packs");
    }

    void sharing()
    {
        // One file with everything in it.
        const auto file = writeTone (elsewhere.getChildFile ("Shared.wav"), 270.0, 24000, 2);
        watch (file);
        const auto text = patchWith ("\"file\": " + quoted (file.getFullPathName())).replace ("\"nodes\": [", "\"nodes\": [ { \"id\": \"b\", \"type\": \"Sampler\", \"properties\": { \"packsample\": \"Night Shift/Samples/Bell.wav\" } },"
                              " { \"id\": \"c\", \"type\": \"Sampler\", \"properties\": { \"sample\": \"Tape Flute\" } }, { \"id\": \"d\", \"type\": \"Sampler\", \"properties\": { \"file\": \"/not/here.wav\" } },");
        const auto zip = temp.getChildFile ("Tone.galliumpack");
        juce::AudioBuffer<float> before;
        {
            Opened opened (text, {});
            before = opened.play();
            juce::String error;
            juce::StringArray missing;
            expect (opened.project.saveToShare (zip, error, missing) && missing == juce::StringArray { "here.wav" }, "a patch to share wasn't saved, or doesn't say what's missing: " + error);
        }
        packs::setFolder (temp.getChildFile ("Other computer/Packs"));
        sounds::setFolder (sounds::Kind::sound, temp.getChildFile ("Other computer/Sounds"));
        const auto away = elsewhere.getSiblingFile ("Elsewhere, moved");
        elsewhere.moveFileTo (away);
        {
            juce::String state;
            {
                auto unpacked = std::make_unique<packs::Unpacked> (zip);
                expect (unpacked->getPacks().size() == 1 && unpacked->getPacks()[0].isOnePatch && unpacked->getPacks()[0].name == "Tone", "a patch to share isn't recognised: " + unpacked->getError());
                Opened opened (unpacked->getPacks()[0].patches[0].file);
                unpacked.reset(); // and with it the folder it was in
                expect (same (before, opened.play()) && ! opened.sampler ("b").isMissing(), "a shared patch lost its sounds");
                const auto patch = temp.getChildFile ("Other computer/Patches/Tone.json");
                patch.create();
                opened.save (patch);
                expect (same (before, Opened (patch).play()), "saved, a shared patch lost its sounds");
                state = opened.project.toHostStateText();
            }
            expect (same (before, playState (state)), "in a project, a shared patch lost its sounds");
        }
        away.moveFileTo (elsewhere);
        packs::setFolder (packsFolder);
        sounds::setFolder (sounds::Kind::sound, soundsFolder);
        checkTheirs ("sharing");
    }

    void recordingsAsFiles()
    {
        // Something Keep that caught: louder than full scale, with what came after it.
        gallium::SamplerNode::LoadedSample sound;
        sound.recording = true;
        sound.sampleRate = 44100.0;
        sound.numChannels = 2;
        sound.numFrames = 30000;
        sound.afterEnd = 300;
        sound.buffer.setSize (2, 30300);
        for (int i = 0; i < 30300; ++i)
        {
            sound.buffer.setSample (0, i, 1.7f * (float) std::sin (i * 0.031));
            sound.buffer.setSample (1, i, 0.2f * (float) std::sin (i * 0.017));
        }
        juce::String oldPatch, state;
        juce::AudioBuffer<float> before;
        const auto patch = patchesFolder.getChildFile ("Take.json");
        {
            recordings::Kept kept;
            const auto id = recordings::keep (sound, kept);
            // As 0.1.4 saved it, inside the patch.
            oldPatch = recordings::addTo (patchWith ("\"recording\": \"" + id + "\"", 8), { id });
            before = playState (oldPatch);
            expect (levelOf (before) > 0.0, "a recording inside an old patch is silent");
        }
        {
            Opened opened (oldPatch, {});
            opened.project.setRootName ("Take");
            const auto text = opened.save (patch);
            expect (text.contains ("\"recording\": \"Take recording.wav\"") && ! text.contains ("flac") && text.length() < 4000 && (int) juce::JSON::parse (text)["version"] == 10, "a recording isn't saved as a file:\n" + text);
            opened.save (patch);
            state = opened.project.toHostStateText();
        }
        const auto wav = soundsFolder.getChildFile ("Take recording.wav");
        expect (wav.existsAsFile() && ! soundsFolder.getChildFile ("Take recording 2.wav").exists(), "a recording was saved more than once");
        watchSounds();
        {
            Opened opened (patch);
            const auto& now = *opened.sampler().getCurrentSample();
            expect (now.recording && now.numFrames == 30000 && now.afterEnd == 300 && juce::exactlyEqual (now.sampleRate, 44100.0), "opened again, a recording isn't one");
            expect (apart (before, opened.play()) <= -199.0, "opened again, a recording is different");
            opened.save (patch);
            opened.save (patchesFolder.getChildFile ("Take again.json"));
            const auto project = opened.project.toHostStateText();
            expect (project.contains ("Take recording.wav|"), "in a project, a recording's file has no name");
            wav.moveFileTo (temp.getChildFile ("away.wav"));
            expect (apart (before, playState (project)) <= -199.0, "without its file, a project lost a recording");
            temp.getChildFile ("away.wav").moveFileTo (wav);
        }
        {
            // The project from before it was a file, opened later and saved as a patch: the same file does.
            Opened opened (state, {});
            opened.project.setRootName ("Take");
            opened.save (patch);
        }
        expect (! soundsFolder.getChildFile ("Take recording 2.wav").exists(), "the same recording was saved again as another file");
        wav.moveFileTo (temp.getChildFile ("away.wav"));
        {
            Opened opened (patch);
            expect (opened.sampler().isMissing() && opened.project.getMissingSounds() == juce::StringArray { "Take recording.wav" }, "a missing recording isn't noticed");
            expect (opened.save (patchesFolder.getChildFile ("Take missing.json")).contains ("\"recording\": \"Take recording.wav\""), "a missing recording's name was lost");
        }
        temp.getChildFile ("away.wav").moveFileTo (wav);

        // To share, and where it can't be a file.
        {
            Opened opened (oldPatch, {});
            opened.project.setRootName ("Take");
            juce::String error;
            juce::StringArray missing;
            const auto zip = temp.getChildFile ("Take.galliumpack");
            expect (opened.project.saveToShare (zip, error, missing) && missing.isEmpty(), "a recording can't be shared: " + error);
            packs::Unpacked unpacked (zip);
            expect (unpacked.getPacks().size() == 1 && apart (before, Opened (unpacked.getPacks()[0].patches[0].file).play()) <= -199.0, "shared, a recording is different");

            sounds::setFolder (sounds::Kind::sound, temp.getChildFile ("Blocked"));
            const auto inside = opened.save (patchesFolder.getChildFile ("Take inside.json"), false);
            expect (inside.contains ("flac") && apart (before, Opened (patchesFolder.getChildFile ("Take inside.json")).play()) <= -199.0, "a recording that can't be a file isn't in the patch");
            sounds::setFolder (sounds::Kind::sound, soundsFolder);
        }
        checkTheirs ("recordings");
    }

    void cantPlay()
    {
        // A file this computer can't play is kept all the same.
        const auto file = elsewhere.getChildFile ("Phone memo.m4a");
        juce::MemoryBlock noise ((size_t) 5000);
        juce::Random random (1);
        for (size_t i = 0; i < noise.getSize(); ++i)
            noise[i] = (char) random.nextInt (256);
        file.replaceWithData (noise.getData(), noise.getSize());
        watch (file);
        gallium::SamplerNode sampler ("s");
        const auto good = writeTone (elsewhere.getChildFile ("Good.wav"), 150.0);
        expect (sampler.loadFile (good) && ! sampler.loadFile (file) && ! sampler.loadFile (elsewhere.getChildFile ("not there.wav")) && sampler.getSoundName().startsWith ("Good.wav|"),
                "a file that can't be played took the place of one that can");

        Opened opened (patchWith ("\"file\": " + quoted (file.getFullPathName())), {});
        expect (opened.sampler().isUnplayable() && opened.project.getMissingSounds().size() == 1 && levelOf (opened.play()) < -100.0, "a file that can't be played isn't noticed, or makes a noise");
        const auto state = opened.project.toHostStateText();
        opened.save (patchesFolder.getChildFile ("Memo.json"));
        expect (bytes (soundsFolder.getChildFile ("Phone memo.m4a")) == noise, "a file that can't be played wasn't copied as it is");
        expect (saveState (*openState (state)).contains ("\"data\""), "a project lost a file that can't be played here");
        file.getSiblingFile ("Empty.wav").create();
        expect (Opened (patchWith ("\"file\": " + quoted (file.getSiblingFile ("Empty.wav").getFullPathName())), {}).sampler().isMissing(), "an empty file isn't noticed");
        checkTheirs ("a file that can't be played");
    }

    void tooBig()
    {
        const auto file = elsewhere.getChildFile ("Whole song.wav");
        {
            // Noise for over nine minutes, in stereo.
            const auto writer = recordings::newWav (file, rate, 2, true);
            juce::AudioBuffer<float> second (2, (int) rate);
            juce::Random random (7);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < second.getNumSamples(); ++i)
                    second.setSample (ch, i, random.nextFloat() - 0.5f);
            for (int i = 0; i < (int) (sounds::maxKept / (8 * (int) rate)) + 1; ++i)
                writer->writeFromAudioSampleBuffer (second, 0, second.getNumSamples());
        }
        const auto text = patchWith ("\"file\": " + quoted (file.getFullPathName()));
        juce::String state;
        juce::AudioBuffer<float> before;
        const auto patch = patchesFolder.getChildFile ("Song.json");
        {
            Opened opened (text, {});
            before = opened.play();
            state = opened.project.toHostStateText();
            expect (levelOf (before) > -10.0 && state.length() < 5000 && state.contains ("\"path\""), "a project doesn't say where a big file is, or holds it");
        }
        expect (same (before, playState (state)), "a project doesn't find a big file");
        {
            Opened opened (text, {});
            expect (opened.save (patch).contains ("\"file\": \"Whole song.wav\""), "a big file isn't copied with the patch");
            state = opened.project.toHostStateText();
        }
        file.deleteFile();
        expect (same (before, Opened (patch).play()) && same (before, playState (state)), "a big file isn't found in the Sounds folder");
        soundsFolder.getChildFile ("Whole song.wav").deleteFile();
        expect (openState (state)->project.getMissingSounds() == juce::StringArray { "Whole song.wav" }, "a big file that's gone isn't noticed");
        checkTheirs ("a big file");
    }

    void movedFolder()
    {
        // The Sounds folder is changed, with the sounds left behind, and then moved.
        const auto patch = patchesFolder.getChildFile ("Tone.json");
        const auto before = Opened (patch).play();
        const auto newFolder = temp.getChildFile ("New sounds");
        sounds::setFolder (sounds::Kind::sound, newFolder, { soundsFolder });
        expect (same (before, Opened (patch).play()), "sounds left in the old folder aren't found");
        sounds::setFolder (sounds::Kind::sound, newFolder);
        expect (Opened (patch).sampler().isMissing(), "a sound was found in a folder that isn't the Sounds folder any more");
        sounds::setFolder (sounds::Kind::sound, soundsFolder);
    }

    void damaged()
    {
        // A project with nonsense where its sounds should be.
        for (const auto* data : { "5", "[]", "{ \"0123456789abcdef\": 3 }", "{ \"0123456789abcdef\": { \"data\": \"////\" } }", "{ \"0123456789abcdef\": { \"data\": \"not base64\" } }",
                                  "{ \"0123456789abcdef\": { \"path\": \"/\" } }", "{ \"0123456789abcdef\": { \"path\": \"relative.wav\" } }", "{ \"..\": { \"data\": \"UklGRg==\" } }" })
        {
            auto p = openState (patchWith ("\"file\": \"lost.wav|0123456789abcdef\"", 10, "\"sounds\": " + juce::String (data) + ", "));
            expect (p->project.getMissingSounds() == juce::StringArray { "lost.wav" } && levelOf (play (*p)) < -100.0, "a damaged sound isn't missing");
            expect (saveState (*p).contains ("lost.wav"), "a damaged sound's name was lost");
        }
        // An id that means another sound isn't settled for by name.
        expect (openState (patchWith ("\"file\": \"Tone A.wav|0123456789abcdef\"", 10))->project.getMissingSounds() == juce::StringArray { "Tone A.wav" }, "another sound with its name was taken for a lost one");
    }
    /** Files whose parts say they're longer, or have more in them, than can be: reading one has to end. */
    void endless()
    {
        const auto id = [] (juce::OutputStream& to, const char* name) { to.write (name, 4); };
        const auto wav = [&] (int channels, bool longTags)
        {
            juce::MemoryOutputStream out;
            id (out, "RIFF"); out.writeInt (1000); id (out, "WAVE");
            id (out, "fmt "); out.writeInt (16); out.writeShort (1); out.writeShort ((short) channels);
            out.writeInt (44100); out.writeInt (44100 * 4); out.writeShort (4); out.writeShort (16);
            if (longTags)
            {
                id (out, "LIST"); out.writeInt (90000); id (out, "INFO"); id (out, "ISFT"); out.writeInt (2); out.writeShort (0);
            }
            else
            {
                id (out, "data"); out.writeInt (60000); out.writeRepeatedByte (1, 60000);
            }
            return out.getMemoryBlock();
        };
        juce::MemoryOutputStream aiff;
        id (aiff, "FORM"); aiff.writeIntBigEndian (1000); id (aiff, "AIFF");
        id (aiff, "SSND"); aiff.writeIntBigEndian (-1); aiff.writeRepeatedByte (0, 200);

        for (const auto& [contents, name] : { std::pair (wav (8194, false), "endless.wav"), std::pair (wav (2, true), "tags.wav"), std::pair (aiff.getMemoryBlock(), "endless.aiff") })
        {
            const auto damagedFile = temp.getChildFile (name);
            damagedFile.replaceWithData (contents.getData(), contents.getSize());
            gallium::wavetables::tagsOf (damagedFile);
            const auto sound = sounds::open (damagedFile);
            expect (sound == nullptr || sound->audio == nullptr, juce::String (name) + " was taken for a sound");
        }
    }
}

bool checkSounds()
{
    temp = juce::File::createTempFile ("gallium-sounds-check");
    temp.createDirectory();
    elsewhere = temp.getChildFile ("Elsewhere");
    patchesFolder = temp.getChildFile ("Patches");
    soundsFolder = temp.getChildFile ("Sounds");
    packsFolder = temp.getChildFile ("Packs");
    patchesFolder.createDirectory();
    const juce::SharedResourcePointer<gallium::settings::SettingsManager> settings; // read now, or the first patch opened would read them and put the folders back
    packs::setFolder (packsFolder);
    sounds::setFolder (sounds::Kind::sound, soundsFolder);
    gallium::patches::setUserFolder (patchesFolder);
    const auto cleanUp = juce::ScopeGuard { []
    {
        packs::setFolder (juce::File());
        sounds::setFolder (sounds::Kind::sound, juce::File());
        gallium::patches::setUserFolder (juce::File());
        temp.deleteRecursively();
    } };

    oldPatches();
    sameName();
    byHand();
    oddNames();
    cantCopy();
    changedFiles();
    undo();
    copies();
    packSounds();
    sharing();
    recordingsAsFiles();
    cantPlay();
    damaged();
    endless();
    movedFolder();
    tooBig();
    return ok;
}
