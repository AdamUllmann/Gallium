#include "Backups.h"

namespace gallium::editor::backups
{

namespace
{
    constexpr int keepNewest = 200;
    const auto keepFor = juce::RelativeTime::days (14);

    void deleteOldBackups()
    {
        auto files = folder().findChildFiles (juce::File::findFiles, false, "*.json");
        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
        {
            return a.getLastModificationTime() > b.getLastModificationTime();
        });

        const auto cutoff = juce::Time::getCurrentTime() - keepFor;
        for (int i = 0; i < files.size(); ++i)
            if (i >= keepNewest || files[i].getLastModificationTime() < cutoff)
                files.getReference (i).deleteFile();
    }
}

juce::File folder()
{
    auto f = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                 .getChildFile ("Gallium").getChildFile ("Autosave");
    f.createDirectory();
    return f;
}

juce::File write (const juce::String& projectName, const juce::String& projectText)
{
    const auto name = juce::File::createLegalFileName (
        (projectName.isNotEmpty() ? projectName : juce::String ("Untitled"))
        + " " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"));

    auto file = folder().getNonexistentChildFile (name, ".json", false);
    if (! file.replaceWithText (projectText))
        return {};

    deleteOldBackups();
    return file;
}

} // namespace gallium::editor::backups
