#include "EffectLibrary.h"
#include "GalliumEffects.h"

namespace gallium::effects
{

namespace
{
    juce::String resourceText (const juce::String& originalFilename)
    {
        for (int i = 0; i < GalliumEffects::namedResourceListSize; ++i)
        {
            if (originalFilename != GalliumEffects::originalFilenames[i])
                continue;

            int size = 0;
            if (const auto* data = GalliumEffects::getNamedResource (GalliumEffects::namedResourceList[i], size))
                return juce::String::fromUTF8 (data, size);
        }
        return {};
    }

    std::vector<Effect> load()
    {
        std::vector<Effect> list;

        const auto index = juce::JSON::parse (resourceText ("index.json"));
        if (auto* entries = index.getProperty ("effects", juce::var()).getArray())
        {
            for (auto& e : *entries)
            {
                const auto fileName = e.getProperty ("file", juce::var()).toString();
                const auto text = resourceText (fileName);
                if (text.isEmpty())
                    continue; // listed but not built in: skip rather than offer one that won't load

                Effect fx;
                fx.name = juce::JSON::parse (text).getProperty ("name", fileName.upToLastOccurrenceOf (".", false, false)).toString();
                fx.category = e.getProperty ("category", "Effects").toString();
                fx.description = e.getProperty ("description", juce::var()).toString();
                fx.text = text;
                list.push_back (std::move (fx));
            }
        }

        return list;
    }
}

const std::vector<Effect>& builtIn()
{
    static const std::vector<Effect> list = load();
    return list;
}

juce::StringArray categories()
{
    juce::StringArray result;
    for (auto& fx : builtIn())
        result.addIfNotAlreadyThere (fx.category);
    return result;
}

} // namespace gallium::effects
