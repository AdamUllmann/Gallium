#include <JuceHeader.h>

#include "PackCheck.h"
#include "PluginProcessor.h"
#include "Editor/Settings.h"
#include "Graph/PackLibrary.h"
#include "Graph/Sounds.h"
#include "Graph/WavetableLibrary.h"
#include "Nodes/OscillatorNode.h"
#include "Nodes/SamplerNode.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>

namespace packs = gallium::packs;

namespace
{
    bool ok = true;
    void expect (bool condition, const juce::String& what)
    {
        if (! condition)
        {
            std::cerr << "packs check: " << what << "\n";
            ok = false;
        }
    }

    using Entries = std::vector<std::pair<juce::String, juce::MemoryBlock>>;
    juce::MemoryBlock bytes (const juce::String& s) { return { s.toRawUTF8(), s.getNumBytesAsUTF8() }; }
    juce::MemoryBlock bytes (const juce::File& f)   { juce::MemoryBlock b; f.loadFileAsData (b); return b; }

    juce::File writeZip (const juce::File& file, const Entries& entries)
    {
        juce::ZipFile::Builder zip;
        for (const auto& [name, data] : entries)
            zip.addEntry (std::make_unique<juce::MemoryInputStream> (data, true), 6, name, juce::Time::getCurrentTime());
        file.deleteFile();
        juce::FileOutputStream out (file);
        zip.writeToStream (out, nullptr);
        return file;
    }

    juce::StringArray entriesOf (const juce::File& file)
    {
        juce::ZipFile zip (file);
        juce::StringArray names;
        for (int i = 0; i < zip.getNumEntries(); ++i)
            names.add (zip.getEntry (i)->filename);
        names.sort (false);
        return names;
    }

    juce::String listing (const packs::Pack& pack)
    {
        juce::StringArray names;
        for (const auto& p : pack.patches)
            names.add (p.group + "/" + p.name + (p.description.isNotEmpty() ? "=" + p.description : juce::String()));
        return names.joinIntoString (", ");
    }

    /** Half a second of a 440 Hz tone. */
    void writeTone (const juce::File& file)
    {
        juce::AudioBuffer<float> tone (1, 24000);
        for (int i = 0; i < tone.getNumSamples(); ++i)
            tone.setSample (0, i, 0.5f * std::sin ((float) i * juce::MathConstants<float>::twoPi * 440.0f / 48000.0f));
        file.getParentDirectory().createDirectory();
        juce::WavAudioFormat format;
        auto stream = std::make_unique<juce::FileOutputStream> (file);
        if (auto* writer = format.createWriterFor (stream.get(), 48000.0, 1, 16, {}, 0))
        {
            stream.release();
            std::unique_ptr<juce::AudioFormatWriter> (writer)->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
        }
    }

    std::unique_ptr<GalliumAudioProcessor> open (const juce::String& patch)
    {
        auto p = std::make_unique<GalliumAudioProcessor>();
        juce::MemoryBlock state;
        juce::MemoryOutputStream (state, false).writeString (patch);
        p->setStateInformation (state.getData(), (int) state.getSize());
        p->setPlayConfigDetails (2, 2, 48000.0, 512);
        p->prepareToPlay (48000.0, 512);
        return p;
    }

    juce::String saved (GalliumAudioProcessor& p)
    {
        juce::MemoryBlock state;
        p.getStateInformation (state);
        return juce::MemoryInputStream (state, false).readString();
    }

    float peakOf (GalliumAudioProcessor& p)
    {
        juce::AudioBuffer<float> buffer (2, 512);
        float peak = 0.0f;
        for (int i = 0; i < 20; ++i)
        {
            juce::MidiBuffer none;
            buffer.clear();
            p.processBlock (buffer, none);
            peak = std::max (peak, buffer.getMagnitude (0, 512));
        }
        return peak;
    }
}

bool checkPacks (const juce::String& patchText)
{
    const auto temp = juce::File::createTempFile ("gallium-packs-check");
    const auto packsFolder = temp.getChildFile ("Packs"), files = temp.getChildFile ("Files");
    files.createDirectory();
    const auto patch = bytes (patchText);
    const juce::SharedResourcePointer<gallium::settings::SettingsManager> settings; // read now, or the first patch opened would read them and put the folder back
    packs::setFolder (packsFolder);
    gallium::patches::setUserFolder (temp.getChildFile ("Patches"));
    const auto cleanUp = juce::ScopeGuard { [&] { packs::setFolder (juce::File()); gallium::patches::setUserFolder (juce::File()); temp.deleteRecursively(); } };

    // Nothing there yet, and looking doesn't make the folder.
    expect (packs::installed().empty() && ! packsFolder.exists(), "an empty packs folder lists something, or was created just by looking");

    // -- A folder of patches is a pack: grouped by folder, without the copy
    // Save makes beside a project, hidden files or anything else.
    const auto made = packsFolder.getChildFile ("Night Shift");
    const auto put = [&] (const juce::String& path, const juce::MemoryBlock& data)
    {
        const auto f = made.getChildFile (path);
        f.getParentDirectory().createDirectory();
        f.replaceWithData (data.getData(), data.getSize());
    };
    put ("Pads/Two.json", patch);
    put ("Bass/One.json", patch);
    put ("Bass/One/project.json", patch);
    put ("Bass/One/graphs/part.json", patch);
    put ("notes.json", bytes ("{ \"not\": \"a patch\" }"));
    put ("License.txt", bytes ("Yours to use."));
    put ("tool.exe", bytes ("MZ"));
    writeTone (made.getChildFile ("Samples/Tone.wav"));

    auto list = packs::installed();
    expect (list.size() == 1 && list[0].name == "Night Shift" && listing (list[0]) == "Bass/One, Pads/Two",
            "a folder of patches lists as: " + (list.empty() ? juce::String ("nothing") : listing (list[0])));
    if (list.empty())
        return false;
    expect (list[0].patches[0].category == "Night Shift", "its patches aren't in the list named after it");

    // -- pack.json gives the order, names, groups and descriptions; anything
    // it leaves out still shows, and what it lists but isn't there doesn't.
    put ("pack.json", bytes (R"({ "format": "gallium-pack", "version": 1, "name": "Night Shift", "author": "Someone",
        "description": "For working late.", "packversion": "1.2", "somethingelse": 7, "patches": [
        { "file": "Pads/Two.json", "category": "Pads", "description": "A wide one" }, { "file": "Pads/Gone.json" },
        { "file": "../../outside.json" }, { "file": "Bass/One.json", "name": "The One", "category": "Low" } ] })"));
    const auto manifestBefore = bytes (made.getChildFile ("pack.json"));
    put ("Bass/Three.json", patch);
    temp.getChildFile ("outside.json").replaceWithText (patchText);
    list = packs::installed();
    const juce::String expected = "Pads/Two=A wide one, Low/The One, Bass/Three";
    expect (listing (list[0]) == expected, "with a pack.json it lists as: " + listing (list[0]));
    expect (list[0].describe() == "Night Shift 1.2 by Someone", "it's described as \"" + list[0].describe() + "\"");

    // -- Its maker's website, if it's a plain https address: the pack is somebody else's file, and it's opened in the browser.
    for (const auto& [address, isFine] : std::initializer_list<std::pair<const char*, bool>> {
             { "https://example.com/someone?a=1&b=2#packs", true }, { "http://example.com", false }, { "file:///etc/passwd", false }, { "javascript:alert(1)", false },
             { "https://example.com/$HOME", false }, { "https://example.com/`x`", false }, { "https://example.com/\\\"x", false }, { "https://example.com@elsewhere.org/", false },
             { "https://ex\xd0\xb0mple.com", false }, { "https://", false }, { "", false } })
    {
        put ("pack.json", bytes (juce::String (R"({ "format": "gallium-pack", "version": 1, "website": ")") + juce::String::fromUTF8 (address) + "\" }"));
        const auto shown = packs::installed()[0].website;
        expect (shown == (isFine ? juce::String (address) : juce::String()), "the website \"" + juce::String::fromUTF8 (address) + "\" is shown as \"" + shown + "\"");
    }
    put ("pack.json", manifestBefore);

    // -- Saved as a file, taken away, and added back: the same pack.
    const auto file = files.getChildFile ("Night Shift.galliumpack");
    juce::StringArray missing;
    expect (packs::exportTo (list[0], file, missing).wasOk() && missing.isEmpty(), "it couldn't be saved as a file");
    expect (entriesOf (file).joinIntoString (", ") == "Bass/One.json, Bass/Three.json, License.txt, Pads/Two.json, Samples/Tone.wav, pack.json",
            "the file holds: " + entriesOf (file).joinIntoString (", "));
    {
        juce::ZipFile zip (file);
        const std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (*zip.getEntry ("pack.json")));
        const auto manifest = juce::JSON::parse (in->readEntireStreamAsString());
        expect ((int) manifest["somethingelse"] == 7, "saving it dropped a key of pack.json's that this Gallium doesn't know");
        expect (manifest["patches"].size() == 3, "its pack.json lists " + juce::String (manifest["patches"].size()) + " patches, not 3");
    }
    {
        packs::Unpacked again (file);
        expect (again.getPacks().size() == 1 && again.installedVersionOf (0).has_value(), "adding it twice isn't noticed");
        expect (! again.isInstalled (0), "a pack whose pack.json has changed counts as the same one");
    }
    expect (packsFolder.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 1, "a pack that wasn't added left something behind");
    made.deleteRecursively();
    {
        packs::Unpacked unpacked (file);
        expect (unpacked.getError().isEmpty() && unpacked.getPacks().size() == 1 && ! unpacked.installedVersionOf (0).has_value(),
                "it doesn't open: " + unpacked.getError());
        if (! unpacked.getPacks().empty())
            expect (unpacked.install (0).wasOk(), "it couldn't be added");
    }
    list = packs::installed();
    expect (list.size() == 1 && listing (list[0]) == expected, "after saving and adding it lists as: " + (list.empty() ? juce::String ("nothing") : listing (list[0])));
    expect (packsFolder.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 1, "adding it left something behind");
    {
        packs::Unpacked again (file);
        expect (again.isInstalled (0), "the same pack again isn't recognised");
        made.getChildFile ("Mine.json").replaceWithText (patchText);
        expect (again.isInstalled (0), "with a patch of your own added to it, the same pack again isn't recognised");
        made.getChildFile ("Bass/One.json").appendText (" ");
        expect (! again.isInstalled (0), "a pack with a changed patch counts as the same one");
        made.getChildFile ("Mine.json").deleteFile();
        made.getChildFile ("Bass/One.json").replaceWithData (patch.getData(), patch.getSize());
    }

    // -- A patch playing one of the pack's samples: it sounds, and is saved
    // by where the sample is in the packs folder, for a Gallium that knows
    // how. Anything else is still saved as every 0.1.x reads it.
    const juce::String samplerPatch = R"({ "format": "gallium-project", "version": 5, "name": "Tone", "graphs": {}, "root": { "id": "main", "name": "Tone",
        "nodes": [ { "id": "tone", "type": "Sampler", "x": 25000, "y": 25000, "properties": { "packsample": "Night Shift/Samples/Tone.wav", "loop": true, "playonload": true } },
                   { "id": "out", "type": "AudioOutput", "x": 25400, "y": 25000 } ],
        "connections": [ { "from": "tone.Left", "to": "out.Left" }, { "from": "tone.Right", "to": "out.Right" } ], "macros": [] } })";
    {
        auto p = open (samplerPatch);
        expect (p->getUnopenedStateReason().isEmpty(), "a patch with a pack's sample doesn't open: " + p->getUnopenedStateReason());
        expect (peakOf (*p) > 0.1f, "a pack's sample is silent");
        const auto text = saved (*p);
        expect (text.contains ("\"packsample\": \"Night Shift/Samples/Tone.wav|") && text.contains ("\"sounds\"") && ! text.contains (packsFolder.getFileName() + "/Night Shift"),
                "in a host's project, a pack's sample isn't there by where it is in the pack, with the sample itself");

        // In a patch file, it's only where it is: an older Gallium finds it too.
        const auto patchFile = files.getChildFile ("Tone.json");
        juce::String error;
        juce::StringArray problems;
        expect (p->project.saveProject (patchFile, error, problems) && problems.isEmpty(), "a patch with a pack's sample couldn't be saved: " + error);
        const auto inFile = patchFile.loadFileAsString();
        expect (inFile.contains ("\"packsample\": \"Night Shift/Samples/Tone.wav\"") && ! inFile.contains ("\"sounds\""), "a pack's sample isn't saved by where it is in the pack");
        expect ((int) juce::JSON::parse (inFile)["version"] == 5, "a patch with a pack's sample isn't saved as format 5");

        // The packs folder moves (Settings > Files): what's loaded still points into it.
        const auto moved = temp.getChildFile ("Moved packs");
        expect (packs::moveFolder (packsFolder, moved), "the packs folder couldn't be moved");
        packs::setFolder (moved);
        expect (saved (*p).contains ("\"packsample\": \"Night Shift/Samples/Tone.wav|"), "after moving the packs folder, a pack's sample is saved some other way");
        expect (peakOf (*open (saved (*p))) > 0.1f, "after moving the packs folder, a pack's sample is silent");
        expect (packs::moveFolder (moved, packsFolder), "the packs folder couldn't be moved back");
        packs::setFolder (packsFolder);

        expect ((int) juce::JSON::parse (saved (*open (patchText)))["version"] == 4, "a patch without one isn't saved as format 4");
    }

    // -- A pack's folder can have another name here: its patches still find its samples, before anyone else's.
    {
        const auto renamed = packsFolder.getChildFile ("Late Shift");
        const auto tone = made.getChildFile ("Tones/Tone.json");
        tone.getParentDirectory().createDirectory();
        tone.replaceWithText (samplerPatch);
        expect (packs::moveFolder (made, renamed), "a pack's folder couldn't be renamed");
        const auto sampleOf = [] (const juce::File& f)
        {
            const auto loaded = gallium::Project::loadFile (f);
            if (loaded.root != nullptr)
                for (const auto& n : loaded.root->getNodes())
                    if (auto* sampler = dynamic_cast<gallium::SamplerNode*> (n.get()))
                        return gallium::sounds::Reference::fromString (sampler->getSoundName(), sampler->isSoundInPack()).name;
            return juce::String();
        };
        const juce::String own = "Late Shift/Samples/Tone.wav";
        expect (sampleOf (renamed.getChildFile ("Tones/Tone.json")) == own, "in a renamed pack, a patch loses its sample");
        writeTone (made.getChildFile ("Samples/Tone.wav")); // another pack with the old name, and a sample called the same
        expect (sampleOf (renamed.getChildFile ("Tones/Tone.json")) == own, "a patch plays another pack's sample instead of its own");
        made.deleteRecursively();
        expect (packs::moveFolder (renamed, made), "a pack's folder couldn't be renamed back");
        made.getChildFile ("Tones").deleteRecursively();
    }

    // -- Other files packs come in.
    const auto packFile = bytes (file);
    const auto names = [] (const packs::Unpacked& u)
    {
        juce::StringArray n;
        for (const auto& p : u.getPacks())
            n.add (p.name + " (" + juce::String ((int) p.patches.size()) + (p.numWavetables > 0 ? " + " + juce::String (p.numWavetables) : juce::String()) + ")");
        n.sort (false);
        return n.joinIntoString (", ") + (u.getError().isNotEmpty() ? " error: " + u.getError() : juce::String());
    };
    const auto opens = [&] (const juce::File& f, const juce::String& as, const juce::String& what)
    {
        const packs::Unpacked u (f);
        expect (names (u) == as, what + " opens as: " + names (u));
    };
    const juce::String day = R"({ "format": "gallium-pack", "version": 1, "name": "Day Shift", "patches": [ { "file": "A.json" } ] })";
    const auto dayFile = bytes (writeZip (files.getChildFile ("day.galliumpack"), { { "pack.json", bytes (day) }, { "A.json", patch } }));
    const auto both = writeZip (files.getChildFile ("Both.galliumpack"), { { "Night Shift.galliumpack", packFile }, { "Day Shift.galliumpack", dayFile } });
    opens (both, "Day Shift (1), Night Shift (3)", "a file holding two pack files");
    opens (writeZip (files.getChildFile ("download.zip"), { { "Shop/Both.galliumpack", bytes (both) }, { "Shop/Read me.txt", bytes ("Hello") } }),
           "Day Shift (1), Night Shift (3)", "a .zip around that");
    opens (writeZip (files.getChildFile ("folders.zip"), { { "Day/pack.json", bytes (day) }, { "Day/A.json", patch }, { "__MACOSX/Day/._A.json", patch } }),
           "Day Shift (1)", "a zipped pack folder");
    opens (writeZip (files.getChildFile ("Loose ones.zip"), { { "A.json", patch }, { "Keys/B.json", patch } }), "Loose ones (2)", "a .zip of plain patches");
    opens (writeZip (files.getChildFile ("x.zip"), { { "My sounds/A.json", patch }, { "My sounds/B.json", patch } }), "My sounds (2)", "a zipped folder of plain patches");
    {
        const auto folder = files.getChildFile ("Unzipped");
        folder.createDirectory();
        folder.getChildFile ("Day Shift.galliumpack").replaceWithData (dayFile.getData(), dayFile.getSize());
        expect (packs::mightHoldPacks (folder) && packs::mightHoldPacks (both) && ! packs::mightHoldPacks (temp.getChildFile ("outside.json")),
                "mightHoldPacks() is wrong");
        opens (folder, "Day Shift (1)", "a folder with a pack file in it");

        const auto loose = files.getChildFile ("From a friend"); // plain patches, as macOS unzips them by itself
        loose.getChildFile ("Keys").createDirectory();
        loose.getChildFile ("Keys/B.json").replaceWithText (patchText);
        expect (packs::mightHoldPacks (loose) && ! packs::mightHoldPacks (packsFolder.getChildFile ("Night Shift/Samples")), "mightHoldPacks() is wrong about folders");
        loose.getChildFile ("A.json").replaceWithText (patchText);
        opens (loose, "From a friend (2)", "a folder of plain patches");
    }

    // -- Someone else's pack with the same name goes beside it; a new version from the same maker replaces it.
    {
        const auto by = [&] (const juce::String& author, const juce::String& version)
        {
            return bytes (writeZip (files.getChildFile ("by.galliumpack"), { { "pack.json", bytes (day.replace ("\"Day Shift\"", "\"Night Shift\", \"author\": \"" + author + "\", \"packversion\": \"" + version + "\"")) }, { "A.json", patch } }));
        };
        const auto adding = [&] (const juce::MemoryBlock& data, const juce::String& as)
        {
            const auto f = files.getChildFile ("add.galliumpack");
            f.replaceWithData (data.getData(), data.getSize());
            packs::Unpacked u (f);
            auto got = names (u);
            if (! u.getPacks().empty())
                got << (u.installedVersionOf (0).has_value() ? " in place of the old one" : u.install (0).wasOk() ? "" : " failed");
            expect (got == as, "with a pack of that name there, another opens as: " + got + ", not " + as);
        };
        adding (by ("Someone Else", "1.0"), "Night Shift (Someone Else) (1)");
        adding (by ("Someone Else", "1.1"), "Night Shift (Someone Else) (1) in place of the old one");
        adding (by ("someone", "2.0"), "Night Shift (1) in place of the old one");
        opens (writeZip (files.getChildFile ("same name.zip"), { { "1.galliumpack", bytes (writeZip (files.getChildFile ("1.zip"), { { "pack.json", bytes (day.replace ("\"Day Shift\"", "\"New\", \"author\": \"A\"")) }, { "A.json", patch } })) },
                                                                 { "2.galliumpack", bytes (writeZip (files.getChildFile ("2.zip"), { { "pack.json", bytes (day.replace ("\"Day Shift\"", "\"New\", \"author\": \"B\"")) }, { "A.json", patch } })) } }),
               "New (1), New (B) (1)", "a file with two makers' packs of the same name");
        packsFolder.getChildFile ("Night Shift (Someone Else)").deleteRecursively();
    }

    // -- A pack file put in the packs or patches folder by hand is waiting to be added, once it's all there; then it's out of the way.
    for (const auto& dir : { packsFolder, gallium::patches::userFolder() })
    {
        const auto byHand = dir.getChildFile ("Day Shift.galliumpack");
        const auto where = " in " + dir.getFileName();
        const auto isWaiting = [&byHand] { return packs::waiting() == juce::Array<juce::File> { byHand }; };
        const auto minutesOld = [&byHand] (int n) { byHand.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::minutes (n)); };

        byHand.replaceWithData (dayFile.getData(), dayFile.getSize());
        expect (packs::waiting().isEmpty(), "a pack file that may still be being copied is taken" + where);
        minutesOld (5);
        expect (isWaiting() && packs::installed().size() == 1, "a pack file isn't noticed" + where);
        packs::putAway (byHand, false);
        expect (byHand.existsAsFile() && packs::waiting().isEmpty(), "a file that couldn't be added is moved, or tried over and over" + where);
        minutesOld (4);
        expect (isWaiting(), "a new copy of a file that couldn't be added isn't noticed" + where);
        packs::putAway (byHand, true);
        const auto added = packsFolder.getChildFile ("Added pack files");
        expect (! byHand.exists() && added.getChildFile ("Day Shift.galliumpack").existsAsFile() && packs::waiting().isEmpty(), "a file that was added isn't put away" + where);
        expect (packs::installed().size() == 1, "the files that were added are listed as a pack");
        added.deleteRecursively();
    }
    packs::putAway (file, true);
    expect (file.existsAsFile(), "a pack file outside Gallium's folders was moved");

    // -- Wavetables: beside a pack's patches, listed in the order its pack.json gives.
    namespace wavetables = gallium::wavetables;
    std::vector<float> waves (5 * 2048);
    for (size_t i = 0; i < waves.size(); ++i)
        waves[i] = std::sin (juce::MathConstants<float>::twoPi * (float) (i / 2048 + 1) * (float) i / 2048.0f);
    const auto table = wavetables::toWav (waves.data(), 5);
    const auto tone = bytes (packsFolder.getChildFile ("Night Shift/Samples/Tone.wav"));
    {
        const auto listed = [] (const juce::File& pack)
        {
            juce::StringArray n;
            for (const auto& t : wavetables::inPack (pack))
                n.add (t.category + "/" + t.name + (t.description.isNotEmpty() ? "=" + t.description : juce::String()));
            return n.joinIntoString (", ");
        };
        const juce::String manifest = R"({ "format": "gallium-pack", "version": 1, "name": "Deep", "patches": [ { "file": "A.json" } ], "wavetables": [
            { "file": "Wavetables/Pads/Air.wav", "category": "Airy", "description": "Thin." }, { "file": "Wavetables/Growls/Jaw.wav", "name": "The Jaw" }, { "file": "Wavetables/Gone.wav" }, { "file": "../Night Shift/Samples/Tone.wav" } ] })";
        const auto zip = writeZip (files.getChildFile ("Deep.galliumpack"), { { "pack.json", bytes (manifest) }, { "A.json", patch }, { "Wavetables/Growls/Bite.wav", table }, { "Wavetables/Growls/Jaw.wav", table }, { "Wavetables/Pads/Air.wav", table } });
        opens (zip, "Deep (1 + 3)", "a pack with patches and wavetables");
        expect (! packs::holdsWavetables (zip) || ! packs::Unpacked (zip).getPacks().empty(), "a pack with wavetables is taken for a set of them");

        packs::Unpacked unpacked (zip);
        expect (unpacked.getPacks().size() == 1 && unpacked.install (0).wasOk(), "a pack with wavetables can't be added");
        const auto folder = packsFolder.getChildFile ("Deep");
        const juce::String inOrder = "Airy/Air=Thin., Growls/The Jaw, Growls/Bite";
        expect (listed (folder) == inOrder, "a pack's wavetables are listed as: " + listed (folder));
        expect (packs::describeContents (36, 12) == "36 patches and 12 wavetables" && packs::describeContents (1, 0) == "1 patch" && packs::describeContents (0, 1) == "1 wavetable", "what's in a pack is described wrongly");

        // Saved as a file.
        const auto packed = files.getChildFile ("Deep again.galliumpack");
        const auto all = packs::installed();
        const auto pack = std::find_if (all.begin(), all.end(), [] (const packs::Pack& p) { return p.name == "Deep"; });
        juce::StringArray lost;
        expect (pack != all.end() && pack->numWavetables == 3 && packs::exportTo (*pack, packed, lost).wasOk() && lost.isEmpty(), "a pack with wavetables can't be saved as a file");
        {
            packs::Unpacked again (packed);
            expect (again.getPacks().size() == 1 && listed (again.getPacks()[0].folder) == inOrder, "a saved pack's wavetables are listed as: " + (again.getPacks().empty() ? again.getError() : listed (again.getPacks()[0].folder)));
        }

        // A patch that plays one: by where it is in the pack, whatever the pack's folder is called here.
        const juce::String playing = R"({ "format": "gallium-project", "version": 10, "name": "T", "graphs": {}, "root": { "id": "main", "name": "T", "nodes": [
            { "id": "osc", "type": "Oscillator", "x": 25000, "y": 25000, "properties": { "waveform": "wavetable", "packtable": "Deep/Wavetables/Growls/Jaw.wav" } },
            { "id": "out", "type": "AudioOutput", "x": 25400, "y": 25000 } ], "connections": [ { "from": "osc.Out", "to": "out.Left" } ], "macros": [] } })";
        {
            auto p = open (playing);
            expect (peakOf (*p) > 0.1f, "a pack's wavetable is silent");
            juce::String error;
            juce::StringArray problems;
            const auto patchFile = temp.getChildFile ("With a table.json");
            expect (p->project.saveProject (patchFile, error, problems) && problems.isEmpty() && patchFile.loadFileAsString().contains ("\"packtable\": \"Deep/Wavetables/Growls/Jaw.wav\""),
                    "a patch with a pack's wavetable isn't saved with where it is in the pack: " + error);
        }
        folder.getChildFile ("Uses it.json").replaceWithText (playing);
        const auto renamed = packsFolder.getChildFile ("Deep down");
        expect (packs::moveFolder (folder, renamed), "a pack's folder couldn't be renamed");
        {
            const auto loaded = gallium::Project::loadFile (renamed.getChildFile ("Uses it.json"));
            const auto* osc = loaded.root != nullptr ? dynamic_cast<const gallium::OscillatorNode*> (loaded.root->findNode ("osc")) : nullptr;
            expect (osc != nullptr && osc->getTable() != nullptr && osc->getTableName().startsWith ("Deep down/Wavetables/Growls/Jaw.wav|"),
                    "in a renamed pack, a patch loses its wavetable: " + (osc != nullptr ? osc->getTableName() : loaded.error));
        }
        renamed.deleteRecursively();
    }

    // -- A set of wavetables as they're sold for any synth: a zip of WAV files, which goes in the Wavetables folder.
    {
        auto plain = table; // with nothing in it to say what it is
        for (size_t i = 0; i + 4 < 200; ++i)
            if (std::memcmp (plain.begin() + i, "clm ", 4) == 0)
                plain[i] = 'x';
        const auto tagged = [&table] (const std::vector<std::pair<const char*, juce::String>>& tags)
        {
            juce::MemoryOutputStream info, file;
            info.write ("INFO", 4);
            for (const auto& [id, text] : tags)
            {
                const auto length = (int) text.getNumBytesAsUTF8() + 1;
                info.write (id, 4);
                info.writeInt (length);
                info.write (text.toRawUTF8(), (size_t) length);
                if (length & 1)
                    info.writeByte (0);
            }
            file << table;
            file.write ("LIST", 4);
            file.writeInt ((int) info.getDataSize());
            file << info.getMemoryBlock();
            return file.getMemoryBlock();
        };
        const auto jaw = tagged ({ { "INAM", "x" }, { "IART", juce::String::fromUTF8 ("Søren") }, { "ICMT", "Opens and\nsnaps shut" }, { "ICOP", "2026 Deep Tables (www.example.com/deep)." } });
        const auto bite = tagged ({ { "IART", juce::String::fromUTF8 ("Søren") }, { "ICMT", "See http://example.com/deep, or \"https://evil$x.com\"" } });

        const auto folder = temp.getChildFile ("Wavetables");
        gallium::sounds::setFolder (gallium::sounds::Kind::wavetable, folder);
        const auto putBack = juce::ScopeGuard { [] { gallium::sounds::setFolder (gallium::sounds::Kind::wavetable, juce::File()); } };
        const auto inFolder = [&folder]
        {
            juce::StringArray n;
            for (const auto& s : wavetables::sections())
                for (const auto& t : s.tables)
                    if (! t.isBuiltIn() && ! s.isPack)
                        n.add (s.name + ": " + t.category + "/" + t.name);
            return n.joinIntoString (", ");
        };

        const auto set = writeZip (files.getChildFile ("download (3).zip"), { { "Deep Tables/Growls/Jaw.wav", jaw }, { "Deep Tables/Growls/Bite.wav", bite }, { "Deep Tables/Pads/Air.wav", plain },
                                                                              { "Deep Tables/License.txt", bytes ("Hello") }, { "Deep Tables/demo.mp3", bytes ("x") }, { "__MACOSX/Deep Tables/._Air.wav", bytes ("x") } });
        juce::String name;
        int count = 0;
        expect (packs::Unpacked (set).getPacks().empty() && packs::holdsWavetables (set) && packs::addWavetables (set, name, count).wasOk() && name == "Deep Tables" && count == 3, "a zip of wavetables can't be added");
        const juce::String as = "Deep Tables: Growls/Bite, Deep Tables: Growls/Jaw, Deep Tables: Pads/Air";
        expect (inFolder() == as && folder.getChildFile ("Deep Tables/License.txt").existsAsFile() && ! folder.getChildFile ("Deep Tables/demo.mp3").exists(), "a set of wavetables is listed as: " + inFolder());
        expect (packs::addWavetables (set, name, count).wasOk() && inFolder() == as, "the same wavetables added again aren't the same");
        folder.getChildFile ("Deep Tables/Growls/Jaw.wav").replaceWithData (plain.getData(), plain.getSize());
        expect (packs::addWavetables (set, name, count).wasOk() && inFolder() == as.replace ("Growls/Jaw,", "Growls/Jaw, Deep Tables: Growls/Jaw2,") && bytes (folder.getChildFile ("Deep Tables/Growls/Jaw.wav")) == plain,
                "adding a wavetable changed one of the user's own: " + inFolder());
        expect (! packs::holdsWavetables (writeZip (files.getChildFile ("Some.zip"), { { "Loop.wav", tone }, { "Loop 2.wav", tone }, { "Two.wav", plain } })), "a zip of sounds, one of which could be a wavetable, is taken for a set of them");
        expect (packs::holdsWavetables (writeZip (files.getChildFile ("Loose.zip"), { { "One.wav", table } })) && ! packs::holdsWavetables (files), "a zip with only a wavetable in it isn't one");

        // Who made them, and where there's more: from the tags any WAV file can have.
        const auto a = files.getChildFile ("jaw.wav"), b = files.getChildFile ("bite.wav");
        a.replaceWithData (jaw.getData(), jaw.getSize());
        b.replaceWithData (bite.getData(), bite.getSize());
        const auto one = wavetables::tagsOf (a), two = wavetables::tagsOf (b), none = wavetables::tagsOf (temp.getChildFile ("not there.wav"));
        expect (one.author == juce::String::fromUTF8 ("Søren") && one.description == "Opens and snaps shut" && one.website == "https://www.example.com/deep", "a wavetable's tags are read as: " + one.author + ", " + one.description + ", " + one.website);
        expect (two.website == "https://example.com/deep" && none.author.isEmpty() && none.website.isEmpty(), "a link in a comment is read as: " + two.website);
        const auto wave = wavetables::from (gallium::sounds::open (a));
        expect (wave != nullptr && wave->getNumWaves() == 5, "a wavetable with tags in it can't be read");
    }

    // -- Files that can't be added say why, and nothing gets out of the pack's folder.
    opens (writeZip (files.getChildFile ("empty.zip"), { { "Read me.txt", bytes ("Hello") } }), " error: There are no Gallium patches in \"empty.zip\".", "a .zip without patches");
    opens (writeZip (files.getChildFile ("drums.zip"), { { "Kick.wav", bytes (packsFolder.getChildFile ("Night Shift/Samples/Tone.wav")) }, { "info.json", bytes ("{ \"tempo\": 90 }") } }),
           " error: There are no Gallium patches in \"drums.zip\".", "somebody's samples");
    files.getChildFile ("broken.galliumpack").replaceWithData (packFile.getData(), packFile.getSize() / 2);
    expect (names (packs::Unpacked (files.getChildFile ("broken.galliumpack"))).contains ("download"), "half a download isn't reported as one");
    opens (writeZip (files.getChildFile ("later.galliumpack"), { { "pack.json", bytes (day.replace ("\"version\": 1", "\"version\": 99")) }, { "A.json", patch } }),
           " error: \"Day Shift\" was made for a newer version of Gallium. Update Gallium to add it.", "a pack from the future");
    {
        packs::Unpacked bad (writeZip (files.getChildFile ("Bad.zip"), { { "../../escaped.json", patch }, { "/escaped.json", patch }, { "C:/escaped.json", patch },
                                                                         { "a/../../../escaped.json", patch }, { "..\\..\\escaped.json", patch }, { "run.exe", bytes ("MZ") },
                                                                         { "Fine.json", patch } }));
        expect (names (bad) == "Bad (1)", "a zip with paths leading out of it opens as: " + names (bad));
        expect (temp.findChildFiles (juce::File::findFiles, true, "*escaped*;*.exe").isEmpty(), "something in a zip was written outside its pack");
        const auto name = day.replace ("Day Shift", "../../Sneaky");
        packs::Unpacked sneaky (writeZip (files.getChildFile ("sneaky.zip"), { { "pack.json", bytes (name) }, { "A.json", patch } }));
        if (! sneaky.getPacks().empty() && sneaky.install (0).wasOk())
            expect (sneaky.getPacks()[0].folder == packsFolder.getChildFile ("Sneaky"),
                    "a pack's name took it out of the packs folder, to " + sneaky.getPacks()[0].folder.getFullPathName());
    }
    expect (packs::fileFor ("../outside.wav") == juce::File() && packs::fileFor ("/etc/passwd") == juce::File() && packs::referenceTo (files).isEmpty(),
            "a sample reference can lead out of the packs folder");
    for (const auto& f : packsFolder.findChildFiles (juce::File::findFilesAndDirectories, false))
        expect (! f.getFileName().startsWith (".adding"), "the temporary folder is still there");
    return ok;
}
