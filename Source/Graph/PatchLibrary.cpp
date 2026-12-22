#include "PatchLibrary.h"
#include "GalliumDemos.h"

namespace gallium::patches
{

namespace
{
    juce::String resourceText (const juce::String& originalFilename)
    {
        for (int i = 0; i < GalliumDemos::namedResourceListSize; ++i)
        {
            if (originalFilename != GalliumDemos::originalFilenames[i])
                continue;

            int size = 0;
            if (const auto* data = GalliumDemos::getNamedResource (GalliumDemos::namedResourceList[i], size))
                return juce::String::fromUTF8 (data, size);
        }
        return {};
    }
}

std::vector<Patch> demos()
{
    std::vector<Patch> list;

    const auto index = juce::JSON::parse (resourceText ("index.json"));
    if (auto* entries = index.getProperty ("demos", juce::var()).getArray())
    {
        for (auto& e : *entries)
        {
            const auto fileName = e.getProperty ("file", juce::var()).toString();
            const auto text = resourceText (fileName);
            if (text.isEmpty())
                continue; // listed but not built in: skip rather than show a patch that won't load

            Patch p;
            p.name = juce::JSON::parse (text).getProperty ("name", fileName.upToLastOccurrenceOf (".", false, false)).toString();
            p.category = e.getProperty ("category", "Instruments").toString();
            p.description = e.getProperty ("description", juce::var()).toString();
            p.builtInText = text;
            list.push_back (std::move (p));
        }
    }

    return list;
}

namespace
{
    juce::File& chosenFolder()
    {
        static juce::File folder;
        return folder;
    }
}

juce::File defaultUserFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
               .getChildFile ("Gallium").getChildFile ("Patches");
}

void setUserFolder (const juce::File& folder)
{
    chosenFolder() = folder;
}

juce::File userFolder()
{
    auto folder = chosenFolder() != juce::File() ? chosenFolder() : defaultUserFolder();
    folder.createDirectory();
    return folder;
}

bool looksLikePatch (const juce::File& file)
{
    // An older patch is a plain graph, from before projects existed.
    const auto v = juce::JSON::parse (file.loadFileAsString());
    const auto format = v.getProperty ("format", juce::var()).toString();
    return format == "gallium-project" || format == "gallium-graph" || v.getProperty ("nodes", juce::var()).isArray();
}

std::vector<Patch> userPatches()
{
    std::vector<Patch> list;

    for (auto& f : userFolder().findChildFiles (juce::File::findFiles, false, "*.json"))
    {
        if (! looksLikePatch (f))
            continue;

        Patch p;
        p.name = f.getFileNameWithoutExtension();
        p.category = "Your patches";
        p.description = "Saved " + f.getLastModificationTime().toString (true, true, false);
        p.file = f;
        list.push_back (std::move (p));
    }

    std::sort (list.begin(), list.end(), [] (const Patch& a, const Patch& b)
    {
        return a.name.compareNatural (b.name) < 0;
    });
    return list;
}

} // namespace gallium::patches
