#include "GraphLibrary.h"

#include <algorithm>

namespace gallium
{

GraphDefinition* GraphLibrary::find (const juce::String& id)
{
    auto it = defs.find (id);
    return it != defs.end() ? &it->second : nullptr;
}

const GraphDefinition* GraphLibrary::find (const juce::String& id) const
{
    auto it = defs.find (id);
    return it != defs.end() ? &it->second : nullptr;
}

GraphDefinition& GraphLibrary::add (GraphDefinition def)
{
    auto id = def.id;
    defs[id] = std::move (def);
    return defs[id];
}

void GraphLibrary::remove (const juce::String& id)
{
    defs.erase (id);
}

std::vector<const GraphDefinition*> GraphLibrary::getSavedSortedByName() const
{
    std::vector<const GraphDefinition*> result;
    for (auto& [id, def] : defs)
        if (! def.draft)
            result.push_back (&def);

    std::sort (result.begin(), result.end(), [] (const GraphDefinition* a, const GraphDefinition* b)
    {
        const int c = a->name.compareIgnoreCase (b->name);
        return c != 0 ? c < 0 : a->id < b->id;
    });
    return result;
}

juce::String GraphLibrary::slugify (const juce::String& name)
{
    juce::String slug;
    bool lastWasDash = false;

    for (auto c : name.toLowerCase())
    {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
        {
            slug += juce::String::charToString (c);
            lastWasDash = false;
        }
        else if (! lastWasDash && slug.isNotEmpty())
        {
            slug += "-";
            lastWasDash = true;
        }
    }

    while (slug.endsWith ("-"))
        slug = slug.dropLastCharacters (1);

    return slug.isEmpty() ? juce::String ("graph") : slug;
}

juce::String GraphLibrary::makeUniqueId (const juce::String& name) const
{
    const auto base = slugify (name);
    auto candidate = base;

    for (int k = 2; candidate == "main" || find (candidate) != nullptr; ++k)
        candidate = base + "-" + juce::String (k);

    return candidate;
}

bool GraphLibrary::isSavedNameTaken (const juce::String& name, const juce::String& exceptId) const
{
    for (auto& [id, def] : defs)
        if (! def.draft && id != exceptId && def.name.trim().equalsIgnoreCase (name.trim()))
            return true;
    return false;
}

juce::String GraphLibrary::makeUniqueSavedName (const juce::String& base) const
{
    auto candidate = base.trim().isEmpty() ? juce::String ("Graph") : base.trim();
    const auto root = candidate;

    for (int k = 2; isSavedNameTaken (candidate); ++k)
        candidate = root + " " + juce::String (k);

    return candidate;
}

} // namespace gallium
