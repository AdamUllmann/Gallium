#include "SkinManager.h"
#include "GalliumBinaryData.h"

namespace gallium::skin
{

namespace
{
    constexpr auto defaultSkinId = "builtin:Dark";

    /** Built-in skins in the order the menu lists them; any others follow alphabetically. */
    const juce::StringArray builtInOrder { "Dark", "Midnight", "Light", "Classic", "Neon" };

    struct BuiltIn { juce::String name; const char* data; int size; };

    juce::Array<BuiltIn> builtIns()
    {
        juce::Array<BuiltIn> list;

        for (int i = 0; i < GalliumBinaryData::namedResourceListSize; ++i)
        {
            const juce::String original (GalliumBinaryData::originalFilenames[i]);
            if (! original.endsWithIgnoreCase (".json"))
                continue;

            int size = 0;
            const auto* data = GalliumBinaryData::getNamedResource (GalliumBinaryData::namedResourceList[i], size);
            list.add ({ original.upToLastOccurrenceOf (".", false, false), data, size });
        }

        std::sort (list.begin(), list.end(), [] (const BuiltIn& a, const BuiltIn& b)
        {
            auto rank = [] (const juce::String& n) { const auto i = builtInOrder.indexOf (n); return i < 0 ? 1000 : i; };
            return rank (a.name) != rank (b.name) ? rank (a.name) < rank (b.name) : a.name < b.name;
        });

        return list;
    }

    juce::Result parse (const juce::String& text, juce::var& out)
    {
        const auto result = juce::JSON::parse (text, out);
        if (result.failed())
            return result;
        if (! out.isObject())
            return juce::Result::fail ("the file isn't a JSON object");
        return juce::Result::ok();
    }

    bool isSkinJson (const juce::var& json)
    {
        return json["format"].toString() == "gallium-skin";
    }

    juce::String displayNameOf (const juce::var& json, const juce::File& file)
    {
        const auto name = json["name"].toString().trim();
        return name.isNotEmpty() ? name : file.getFileNameWithoutExtension();
    }
}

//==============================================================================
SkinManager::SkinManager()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "Gallium";
    options.filenameSuffix = ".settings";
   #if JUCE_LINUX || JUCE_BSD
    options.folderName = ".config/Gallium";   // JUCE would otherwise use a visible ~/Gallium
   #else
    options.folderName = "Gallium";
   #endif
    options.osxLibrarySubFolder = "Application Support";
    options.ignoreCaseOfKeyNames = true;
    settings = std::make_unique<juce::PropertiesFile> (options);

    setActive (&active);
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);

    const auto saved = settings->getValue ("skin", defaultSkinId);
    if (! select (saved, false))
        select (defaultSkinId, false);

    startTimer (700);
}

SkinManager::~SkinManager()
{
    stopTimer();

    if (&juce::LookAndFeel::getDefaultLookAndFeel() == &lookAndFeel)
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);

    setActive (nullptr);
}

juce::File SkinManager::getSkinsFolder() const
{
    auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                      .getChildFile ("Gallium").getChildFile ("Skins");
    folder.createDirectory();
    return folder;
}

juce::File SkinManager::getActiveFile() const
{
    return activeId.startsWith ("user:") ? getSkinsFolder().getChildFile (activeId.fromFirstOccurrenceOf (":", false, false))
                                         : juce::File();
}

juce::Array<SkinManager::Entry> SkinManager::getSkins() const
{
    juce::Array<Entry> list;

    for (const auto& b : builtIns())
        list.add ({ "builtin:" + b.name, b.name, true, {} });

    juce::Array<Entry> user;
    for (const auto& file : getSkinsFolder().findChildFiles (juce::File::findFiles, false, "*.json"))
    {
        juce::var json;
        if (parse (file.loadFileAsString(), json).wasOk() && isSkinJson (json))
            user.add ({ "user:" + file.getFileName(), displayNameOf (json, file), false, file });
    }

    std::sort (user.begin(), user.end(), [] (const Entry& a, const Entry& b) { return a.name.compareNatural (b.name) < 0; });
    list.addArray (user);
    return list;
}

juce::String SkinManager::idForName (const juce::String& name) const
{
    for (const auto& e : getSkins())
        if (e.name.equalsIgnoreCase (name) || (! e.builtIn && e.file.getFileNameWithoutExtension().equalsIgnoreCase (name)))
            return e.id;
    return {};
}

bool SkinManager::read (const juce::String& id, Skin& out, juce::StringArray& problems, juce::Array<juce::File>& filesRead, int depth) const
{
    if (depth > 8)
    {
        problems.add ("\"base\" skins refer to each other in a loop");
        return false;
    }

    juce::String text;
    juce::File file;

    if (id.startsWith ("builtin:"))
    {
        const auto name = id.fromFirstOccurrenceOf (":", false, false);
        for (const auto& b : builtIns())
            if (b.name == name)
                text = juce::String::fromUTF8 (b.data, b.size);

        if (text.isEmpty())
        {
            problems.add ("there is no built-in skin called \"" + name + "\"");
            return false;
        }
    }
    else if (id.startsWith ("user:"))
    {
        file = getSkinsFolder().getChildFile (id.fromFirstOccurrenceOf (":", false, false));
        filesRead.add (file);

        if (! file.existsAsFile())
        {
            problems.add (file.getFileName() + " was not found in " + getSkinsFolder().getFullPathName());
            return false;
        }

        text = file.loadFileAsString();
    }
    else
    {
        problems.add ("unknown skin \"" + id + "\"");
        return false;
    }

    juce::var json;
    if (const auto result = parse (text, json); result.failed())
    {
        problems.add ((file == juce::File() ? id : file.getFileName()) + ": " + result.getErrorMessage());
        return false;
    }

    if (! isSkinJson (json))
        problems.add ("\"format\" should be \"gallium-skin\"");

    if (json.hasProperty ("base"))
    {
        const auto baseName = json["base"].toString();
        const auto baseId = idForName (baseName);

        if (baseId.isEmpty())
            problems.add ("base skin \"" + baseName + "\" was not found; starting from Dark");
        else if (baseId != id)
            read (baseId, out, problems, filesRead, depth + 1);
    }

    applyJson (out, json, problems);

    if (! json.hasProperty ("name"))
        out.name = file.getFileNameWithoutExtension();

    out.sourceFile = file;
    return true;
}

bool SkinManager::select (const juce::String& id, bool remember)
{
    Skin skin;
    juce::StringArray problems;
    juce::Array<juce::File> files;

    if (! read (id, skin, problems, files, 0))
    {
        warnings = problems;
        sendChangeMessage();
        return false;
    }

    activate (id, std::move (skin), problems, files);

    if (remember)
    {
        settings->setValue ("skin", id);
        settings->saveIfNeeded();
    }

    return true;
}

void SkinManager::activate (const juce::String& id, Skin skin, juce::StringArray problems, juce::Array<juce::File> files)
{
    active = std::move (skin);
    activeId = id;

    lookAndFeel.applySkin (active, problems);
    warnings = problems;

    watched.clearQuick();
    for (const auto& f : files)
        watched.add ({ f, f.getLastModificationTime() });

    sendChangeMessage();
}

void SkinManager::timerCallback()
{
    bool changed = false;
    for (const auto& w : watched)
        changed = changed || w.file.getLastModificationTime() != w.modified;

    if (! changed)
        return;

    Skin skin;
    juce::StringArray problems;
    juce::Array<juce::File> files;

    if (read (activeId, skin, problems, files, 0))
    {
        activate (activeId, std::move (skin), problems, files);
        return;
    }

    // Mid-edit and doesn't parse: keep showing the last good version, and
    // say what's wrong. Try again on the next save.
    warnings = problems;
    for (auto& w : watched)
        w.modified = w.file.getLastModificationTime();
    sendChangeMessage();
}

juce::Result SkinManager::createFromActive (const juce::String& name)
{
    const auto trimmed = name.trim();
    if (trimmed.isEmpty())
        return juce::Result::fail ("The skin needs a name.");

    const auto file = getSkinsFolder().getChildFile (juce::File::createLegalFileName (trimmed) + ".json").getNonexistentSibling();

    auto copy = active;
    copy.name = trimmed;
    copy.author = {};
    copy.description = "Made from " + active.name + ".";

    // Font files named relative to the original skin keep working only if
    // they're next to the new file too.
    for (auto* f : { &copy.font.file, &copy.font.boldFile, &copy.font.italicFile })
        if (f->isNotEmpty() && active.sourceFile != juce::File())
        {
            const auto source = active.sourceFile.getSiblingFile (*f);
            const auto target = file.getSiblingFile (*f);
            if (source.existsAsFile() && ! target.exists())
                source.copyFileTo (target);
        }

    if (! file.replaceWithText (juce::JSON::toString (toJson (copy)) + "\n"))
        return juce::Result::fail ("Couldn't write " + file.getFullPathName());

    select ("user:" + file.getFileName());
    return juce::Result::ok();
}

juce::Result SkinManager::install (const juce::File& source)
{
    juce::var json;
    if (const auto result = parse (source.loadFileAsString(), json); result.failed())
        return juce::Result::fail (source.getFileName() + " couldn't be read: " + result.getErrorMessage());
    if (! isSkinJson (json))
        return juce::Result::fail (source.getFileName() + " isn't a Gallium skin (it has no \"format\": \"gallium-skin\").");

    const auto folder = getSkinsFolder();
    auto target = source;

    if (source.getParentDirectory() != folder)
    {
        target = folder.getChildFile (source.getFileName());
        if (target.exists())
            target = target.getNonexistentSibling();

        if (! source.copyFileTo (target))
            return juce::Result::fail ("Couldn't copy the skin into " + folder.getFullPathName());

        for (const auto key : { "file", "boldFile", "italicFile" })
        {
            const auto relative = json["font"][key].toString();
            if (relative.isEmpty())
                continue;

            const auto fontSource = source.getSiblingFile (relative);
            const auto fontTarget = target.getSiblingFile (relative);
            if (fontSource.existsAsFile() && ! fontTarget.exists())
            {
                fontTarget.getParentDirectory().createDirectory();
                fontSource.copyFileTo (fontTarget);
            }
        }
    }

    select ("user:" + target.getFileName());
    return juce::Result::ok();
}

} // namespace gallium::skin
