#include <JuceHeader.h>

#include "PackCheck.h"
#include "PluginProcessor.h"
#include "Editor/Settings.h"
#include "Graph/PackLibrary.h"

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
    const auto cleanUp = juce::ScopeGuard { [&] { packs::setFolder (juce::File()); temp.deleteRecursively(); } };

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
    put ("Bass/Three.json", patch);
    temp.getChildFile ("outside.json").replaceWithText (patchText);
    list = packs::installed();
    const juce::String expected = "Pads/Two=A wide one, Low/The One, Bass/Three";
    expect (listing (list[0]) == expected, "with a pack.json it lists as: " + listing (list[0]));
    expect (list[0].describe() == "Night Shift 1.2 by Someone", "it's described as \"" + list[0].describe() + "\"");

    // -- Saved as a file, taken away, and added back: the same pack.
    const auto file = files.getChildFile ("Night Shift.galliumpack");
    expect (packs::exportTo (list[0], file).wasOk(), "it couldn't be saved as a file");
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
        expect (text.contains ("\"packsample\": \"Night Shift/Samples/Tone.wav\"") && ! text.contains (packsFolder.getFileName() + "/Night Shift"),
                "a pack's sample isn't saved by where it is in the pack");
        expect ((int) juce::JSON::parse (text)["version"] == 5, "a patch with a pack's sample isn't saved as format 5");

        // The packs folder moves (Settings > Files): what's loaded still points into it.
        const auto moved = temp.getChildFile ("Moved packs");
        expect (packs::moveFolder (packsFolder, moved), "the packs folder couldn't be moved");
        packs::setFolder (moved);
        expect (saved (*p).contains ("\"packsample\": \"Night Shift/Samples/Tone.wav\""), "after moving the packs folder, a pack's sample is saved some other way");
        expect (peakOf (*open (saved (*p))) > 0.1f, "after moving the packs folder, a pack's sample is silent");
        expect (packs::moveFolder (moved, packsFolder), "the packs folder couldn't be moved back");
        packs::setFolder (packsFolder);

        expect ((int) juce::JSON::parse (saved (*open (patchText)))["version"] == 4, "a patch without one isn't saved as format 4");
    }

    // -- Other files packs come in.
    const auto packFile = bytes (file);
    const auto names = [] (const packs::Unpacked& u)
    {
        juce::StringArray n;
        for (const auto& p : u.getPacks())
            n.add (p.name + " (" + juce::String ((int) p.patches.size()) + ")");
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
    }

    // -- Files that can't be added say why, and nothing gets out of the pack's folder.
    opens (writeZip (files.getChildFile ("empty.zip"), { { "Read me.txt", bytes ("Hello") } }), " error: There are no Gallium patches in \"empty.zip\".", "a .zip without patches");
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
