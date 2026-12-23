#include "PackLibrary.h"

#include <algorithm>
#include <functional>
#include <mutex>
#include <set>

namespace gallium::packs
{

namespace
{
    constexpr int packFormatVersion = 1; // the newest "version" this reads
    const juce::String manifestName { "pack.json" };

    // More than any real pack holds; enough to stop a broken or hostile file filling the disk.
    constexpr juce::int64 maxUnpackedBytes = 8LL * 1024 * 1024 * 1024;
    constexpr juce::int64 maxUnpackedFiles = 50000;
    constexpr int maxDepth = 4;

    // What a pack is made of. Anything else in a pack file is left out.
    const juce::StringArray packFileTypes { ".json", ".txt", ".md", ".pdf", ".png", ".jpg", ".jpeg", ".mid",
                                            ".wav", ".aif", ".aiff", ".flac", ".ogg", ".mp3" };

    bool isPackFileType (const juce::String& fileName)
    {
        for (const auto& type : packFileTypes)
            if (fileName.endsWithIgnoreCase (type))
                return true;
        return false;
    }

    bool isHidden (const juce::File& f) { return f.getFileName().startsWithChar ('.') || f.getFileName() == "__MACOSX"; }

    std::vector<juce::File> children (const juce::File& dir, int whatToLookFor, const juce::String& wildcard = "*")
    {
        std::vector<juce::File> files;
        for (const auto& f : dir.findChildFiles (whatToLookFor, false, wildcard))
            if (! isHidden (f))
                files.push_back (f);
        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
        {
            return a.getFileName().compareNatural (b.getFileName()) < 0;
        });
        return files;
    }

    /** The folder Save writes beside a project ("Bass/" for "Bass.json"): a second copy of it, not part of a pack. */
    bool isProjectFolder (const juce::File& dir)
    {
        return dir.getSiblingFile (dir.getFileName() + ".json").existsAsFile();
    }

    juce::var readManifest (const juce::File& dir)
    {
        const auto file = dir.getChildFile (manifestName);
        if (! file.existsAsFile())
            return {};
        const auto v = juce::JSON::parse (file.loadFileAsString());
        return v.getProperty ("format", juce::var()).toString() == "gallium-pack" ? v : juce::var();
    }

    juce::String text (const juce::var& v, const char* key)
    {
        return v.getProperty (key, juce::var()).toString().trim();
    }

    juce::String relativePath (const juce::File& file, const juce::File& dir)
    {
        return file.getRelativePathFrom (dir).replaceCharacter ('\\', '/');
    }

    /** Every patch in `dir` that isn't in `listed`, each in the group named after the first folder it's in. */
    void findPatches (const juce::File& dir, const juce::String& group, const std::set<juce::String>& listed,
                      std::vector<patches::Patch>& found, int depth = 0)
    {
        for (const auto& f : children (dir, juce::File::findFiles, "*.json"))
        {
            if (f.getFileName() == manifestName || listed.count (f.getFullPathName()) > 0 || ! patches::looksLikePatch (f))
                continue;

            patches::Patch p;
            p.name = f.getFileNameWithoutExtension();
            p.group = group;
            p.file = f;
            found.push_back (std::move (p));
        }

        if (depth >= maxDepth)
            return;

        for (const auto& d : children (dir, juce::File::findDirectories))
            if (! isProjectFolder (d))
                findPatches (d, group.isNotEmpty() || d.getFileName() == "Patches" ? group : d.getFileName(), listed, found, depth + 1);
    }

    Pack readPack (const juce::File& dir)
    {
        const auto manifest = readManifest (dir);

        Pack pack;
        pack.folder = dir;
        pack.name = text (manifest, "name");
        pack.author = text (manifest, "author");
        pack.description = text (manifest, "description");
        pack.packVersion = text (manifest, "packversion");

        std::set<juce::String> listed;
        if (const auto* entries = manifest.getProperty ("patches", juce::var()).getArray())
        {
            for (const auto& e : *entries)
            {
                const auto path = text (e, "file");
                const auto file = path.isEmpty() || juce::File::isAbsolutePath (path) ? juce::File() : dir.getChildFile (path);
                if (! file.existsAsFile() || ! file.isAChildOf (dir) || ! listed.insert (file.getFullPathName()).second)
                    continue;

                patches::Patch p;
                p.name = text (e, "name");
                if (p.name.isEmpty())
                    p.name = file.getFileNameWithoutExtension();
                p.group = text (e, "category");
                p.description = text (e, "description");
                p.file = file;
                pack.patches.push_back (std::move (p));
            }
        }
        findPatches (dir, {}, listed, pack.patches);

        // Each group's patches together, the groups in the order they first come up.
        juce::StringArray groups;
        for (const auto& p : pack.patches)
            groups.addIfNotAlreadyThere (p.group);
        std::stable_sort (pack.patches.begin(), pack.patches.end(), [&groups] (const patches::Patch& a, const patches::Patch& b)
        {
            return groups.indexOf (a.group) < groups.indexOf (b.group);
        });
        return pack;
    }

    /** `pack`'s patches belong to the list named after it. */
    void nameList (Pack& pack)
    {
        for (auto& p : pack.patches)
            p.category = pack.name;
    }

    juce::String folderNameFor (const juce::String& packName)
    {
        // A dot at the start hides a folder; Windows drops dots and spaces from the end.
        return juce::File::createLegalFileName (packName).trimCharactersAtStart (". ").trimCharactersAtEnd (". ");
    }

    /** An entry's path in a zip, made safe to unpack; empty for one to leave out. */
    juce::String safePath (const juce::String& entryName)
    {
        const auto path = entryName.replaceCharacter ('\\', '/');
        if (path.startsWithChar ('/') || path.endsWithChar ('/') || path.containsChar (':'))
            return {};
        for (const auto& part : juce::StringArray::fromTokens (path, "/", ""))
            if (part.trim().isEmpty() || part.startsWithChar ('.') || part == "__MACOSX") // ".." too
                return {};
        return path;
    }

    std::mutex folderLock; // a host may restore a project, and so look up samples, off the message thread
    juce::File chosenFolder;
    std::vector<juce::File> earlierFolders; // where packs were kept before, this session
}

//==============================================================================
juce::String Pack::describe() const
{
    return name + (packVersion.isNotEmpty() ? " " + packVersion : juce::String())
                + (author.isNotEmpty() ? " by " + author : juce::String());
}

juce::File defaultFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
               .getChildFile ("Gallium").getChildFile ("Packs");
}

juce::File folder()
{
    const std::lock_guard<std::mutex> guard (folderLock);
    return chosenFolder != juce::File() ? chosenFolder : defaultFolder();
}

void setFolder (const juce::File& newFolder)
{
    const auto before = folder();
    const std::lock_guard<std::mutex> guard (folderLock);
    if (newFolder == chosenFolder)
        return;
    chosenFolder = newFolder;
    earlierFolders.push_back (before);
}

std::vector<Pack> installed()
{
    std::vector<Pack> list;
    for (const auto& dir : children (folder(), juce::File::findDirectories))
    {
        auto pack = readPack (dir);
        if (pack.patches.empty() && ! readManifest (dir).isObject())
            continue; // some other folder
        pack.name = dir.getFileName();
        nameList (pack);
        list.push_back (std::move (pack));
    }
    return list;
}

bool mightHoldPacks (const juce::File& file)
{
    if (file.isDirectory())
        return file.getChildFile (manifestName).existsAsFile()
            || file.getNumberOfChildFiles (juce::File::findFiles, "*" + fileExtension) > 0;
    return file.hasFileExtension (fileExtension) || file.hasFileExtension (".zip");
}

juce::Result remove (const Pack& pack)
{
    if (! pack.folder.isDirectory() || pack.folder.getParentDirectory() != folder())
        return juce::Result::fail ("It isn't in your packs folder any more.");
    if (! pack.folder.moveToTrash())
        return juce::Result::fail ("Its folder couldn't be moved to the " + trashName + ". Something may be using a file in it. "
                                   "You can also delete the folder yourself:\n" + pack.folder.getFullPathName());
    return juce::Result::ok();
}

bool moveFolder (const juce::File& from, const juce::File& to)
{
    if (to.exists())
        return false;
    if (from.moveFileTo (to))
        return true;

    // Another drive: copy, then delete the original.
    if (from.copyDirectoryTo (to))
        return from.deleteRecursively();
    to.deleteRecursively();
    return false;
}

//==============================================================================
Unpacked::Unpacked (const juce::File& source)
    : bytesLeft (maxUnpackedBytes), filesLeft (maxUnpackedFiles)
{
    // Beside the installed packs, so installing one is only a rename.
    const auto packsFolder = folder();
    if (! packsFolder.createDirectory())
    {
        error = "Couldn't create your packs folder, " + packsFolder.getFullPathName() + ".";
        return;
    }
    staging = packsFolder.getNonexistentChildFile (".adding", {}, false);

    const auto name = source.isDirectory() ? source.getFileName() : source.getFileNameWithoutExtension();
    const auto first = staging.getChildFile (juce::String (++stagedFolders));
    if (! unpack (source, first))
        return;

    collect (first, name, 0);
    if (packs.empty() && error.isEmpty())
        error = "There are no Gallium patches in \"" + source.getFileName() + "\".";
}

Unpacked::~Unpacked()
{
    if (staging != juce::File())
        staging.deleteRecursively();
}

bool Unpacked::unpack (const juce::File& source, const juce::File& target)
{
    if (! target.createDirectory())
    {
        error = "Couldn't write to your packs folder, " + folder().getFullPathName() + ".";
        return false;
    }

    const auto couldntWrite = [this] (const juce::File& f)
    {
        error = "Couldn't write \"" + f.getFileName() + "\" to your packs folder. Is the disk full?";
        return false;
    };
    const auto wanted = [] (const juce::String& name) { return isPackFileType (name) || name.endsWithIgnoreCase (fileExtension); };

    if (source.isDirectory())
    {
        for (const auto& f : source.findChildFiles (juce::File::findFiles, true, "*", juce::File::FollowSymlinks::no))
        {
            const auto path = safePath (f.getRelativePathFrom (source));
            if (path.isEmpty() || ! wanted (path) || f.isSymbolicLink())
                continue;
            const auto to = target.getChildFile (path);
            if (--filesLeft < 0 || (bytesLeft -= f.getSize()) < 0 || ! to.getParentDirectory().createDirectory() || ! f.copyFileTo (to))
                return couldntWrite (to);
        }
        return true;
    }

    juce::ZipFile zip (source);
    if (zip.getNumEntries() == 0)
    {
        error = "\"" + source.getFileName() + "\" isn't a pack Gallium can read. If you downloaded it, the download may not have finished.";
        return false;
    }

    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        const auto& entry = *zip.getEntry (i);
        const auto path = safePath (entry.filename);
        if (path.isEmpty() || ! wanted (path) || entry.isSymbolicLink)
            continue;

        const auto to = target.getChildFile (path);
        const std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
        if (in == nullptr || --filesLeft < 0 || ! to.isAChildOf (target) || ! to.getParentDirectory().createDirectory())
            return couldntWrite (to);

        juce::FileOutputStream out (to);
        if (out.failedToOpen())
            return couldntWrite (to);

        // The size the zip gives is only what it says: count what comes out.
        const auto written = out.writeFromInputStream (*in, juce::jmin (bytesLeft, entry.uncompressedSize + 1));
        bytesLeft -= written;
        out.flush();
        if (written != entry.uncompressedSize || out.getStatus().failed())
        {
            error = "\"" + source.getFileName() + "\" is damaged: \"" + path + "\" in it couldn't be read. "
                    "If you downloaded it, download it again.";
            return false;
        }
    }
    return true;
}

void Unpacked::collect (const juce::File& dir, const juce::String& nameIfUnnamed, int depth)
{
    if (readManifest (dir).isObject())
    {
        add (readPack (dir), nameIfUnnamed);
        return;
    }

    // Packs inside it: files, then folders.
    const auto before = packs.size();
    auto packFiles = dir.findChildFiles (juce::File::findFiles, true, "*" + fileExtension);
    std::sort (packFiles.begin(), packFiles.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    if (depth < maxDepth)
        for (const auto& f : packFiles)
        {
            const auto inner = staging.getChildFile (juce::String (++stagedFolders));
            if (! unpack (f, inner))
                return;
            f.deleteFile();
            collect (inner, f.getFileNameWithoutExtension(), depth + 1);
            if (error.isNotEmpty())
                return;
        }
    for (const auto& d : dir.findChildFiles (juce::File::findDirectories, true))
        if (readManifest (d).isObject())
            add (readPack (d), d.getFileName());
    if (packs.size() > before || error.isNotEmpty())
        return;

    // No pack.json anywhere: a folder of patches is a pack too. Zipping a
    // folder often puts that one folder in the zip, so look inside it.
    auto base = dir;
    auto name = nameIfUnnamed;
    while (children (base, juce::File::findFiles).empty() && children (base, juce::File::findDirectories).size() == 1)
    {
        base = children (base, juce::File::findDirectories).front();
        name = base.getFileName();
    }
    if (auto pack = readPack (base); ! pack.patches.empty())
        add (std::move (pack), name);
}

void Unpacked::add (Pack pack, const juce::String& nameIfUnnamed)
{
    if (folderNameFor (pack.name).isEmpty())
        pack.name = nameIfUnnamed;
    pack.name = folderNameFor (pack.name);
    if (pack.name.isEmpty())
        pack.name = "Untitled pack";

    if ((int) readManifest (pack.folder).getProperty ("version", 0) > packFormatVersion)
    {
        error = "\"" + pack.name + "\" was made for a newer version of Gallium. Update Gallium to add it.";
        return;
    }
    if (pack.patches.empty())
    {
        error = "\"" + pack.name + "\" has no patches in it.";
        return;
    }
    nameList (pack);
    packs.push_back (std::move (pack));
}

std::optional<Pack> Unpacked::installedVersionOf (size_t index) const
{
    const auto target = folder().getChildFile (packs[index].name);
    if (! target.isDirectory())
        return std::nullopt;
    auto pack = readPack (target);
    pack.name = target.getFileName();
    return pack;
}

juce::Result Unpacked::install (size_t index)
{
    auto& pack = packs[index];
    const auto target = folder().getChildFile (pack.name);
    if (target.exists() && ! target.moveToTrash())
        return juce::Result::fail ("The \"" + pack.name + "\" you already have couldn't be moved to the " + trashName + ". "
                                   "Something may be using a file in it.");
    if (! moveFolder (pack.folder, target))
        return juce::Result::fail ("Couldn't write \"" + pack.name + "\" to your packs folder, " + folder().getFullPathName() + ".");
    pack.folder = target;
    return juce::Result::ok();
}

//==============================================================================
juce::Result exportTo (const Pack& pack, const juce::File& file)
{
    // The folder as it is now, whatever the list showed.
    const auto now = readPack (pack.folder);
    if (now.patches.empty())
        return juce::Result::fail ("\"" + pack.name + "\" has no patches in it.");

    // What pack.json already says stays; the patches are listed afresh.
    auto manifest = readManifest (pack.folder);
    if (! manifest.isObject())
        manifest = juce::var (new juce::DynamicObject());
    auto* root = manifest.getDynamicObject();
    root->setProperty ("format", "gallium-pack");
    root->setProperty ("version", juce::jmax (1, (int) manifest.getProperty ("version", 1)));
    if (text (manifest, "name").isEmpty() || folderNameFor (text (manifest, "name")) != pack.name)
        root->setProperty ("name", pack.name); // its folder was renamed

    juce::Array<juce::var> entries;
    std::set<juce::String> patchFiles;
    for (const auto& p : now.patches)
    {
        auto* e = new juce::DynamicObject();
        entries.add (juce::var (e));
        e->setProperty ("file", relativePath (p.file, pack.folder));
        if (p.name != p.file.getFileNameWithoutExtension())
            e->setProperty ("name", p.name);
        if (p.group.isNotEmpty())
            e->setProperty ("category", p.group);
        if (p.description.isNotEmpty())
            e->setProperty ("description", p.description);
        patchFiles.insert (p.file.getFullPathName());
    }
    root->setProperty ("patches", entries);

    const auto manifestText = juce::JSON::toString (manifest);
    juce::ZipFile::Builder zip;
    zip.addEntry (std::make_unique<juce::MemoryInputStream> (manifestText.toRawUTF8(), manifestText.getNumBytesAsUTF8(), true),
                  9, manifestName, juce::Time::getCurrentTime());

    // The patches, and what goes with them -- but not the project folders Save writes.
    std::function<void (const juce::File&, int)> addFolder = [&] (const juce::File& dir, int depth)
    {
        for (const auto& f : children (dir, juce::File::findFiles))
        {
            const bool json = f.hasFileExtension (".json");
            if (! f.isSymbolicLink() && (json ? patchFiles.count (f.getFullPathName()) > 0 : isPackFileType (f.getFileName())))
                zip.addFile (f, 9, relativePath (f, pack.folder));
        }
        if (depth < maxDepth)
            for (const auto& d : children (dir, juce::File::findDirectories))
                if (! isProjectFolder (d) && ! d.isSymbolicLink())
                    addFolder (d, depth + 1);
    };
    addFolder (pack.folder, 0);

    // Written beside it first, so a failure leaves any earlier file alone.
    juce::TemporaryFile temp (file);
    {
        juce::FileOutputStream out (temp.getFile());
        if (out.failedToOpen() || ! zip.writeToStream (out, nullptr) || (out.flush(), out.getStatus().failed()))
            return juce::Result::fail ("Couldn't write \"" + file.getFullPathName() + "\". Check that you can save to that folder.");
    }
    return temp.overwriteTargetFileWithTemporary()
             ? juce::Result::ok()
             : juce::Result::fail ("Couldn't write \"" + file.getFullPathName() + "\". Check that you can save to that folder.");
}

//==============================================================================
juce::String referenceTo (const juce::File& file)
{
    const auto now = folder();
    if (file == juce::File())
        return {};
    if (file.isAChildOf (now))
        return relativePath (file, now);

    // The packs were moved while this was loaded.
    const std::lock_guard<std::mutex> guard (folderLock);
    for (const auto& earlier : earlierFolders)
        if (file.isAChildOf (earlier) && now.getChildFile (relativePath (file, earlier)).existsAsFile())
            return relativePath (file, earlier);
    return {};
}

juce::File fileFor (const juce::String& reference)
{
    // Only ever something in the packs folder.
    const auto path = safePath (reference);
    return path.isNotEmpty() ? folder().getChildFile (path) : juce::File();
}

} // namespace gallium::packs
