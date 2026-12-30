#include "PackLibrary.h"
#include "Sounds.h"
#include "WavetableLibrary.h"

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

    const juce::String stagingName { ".adding" };             // see Unpacked
    const juce::String addedFilesName { "Added pack files" }; // see putAway()

    // What a pack is made of. Anything else in a pack file is left out.
    const juce::StringArray soundFileTypes { ".wav", ".aif", ".aiff", ".flac", ".ogg", ".mp3", ".m4a", ".wma" };
    const juce::StringArray otherFileTypes { ".json", ".txt", ".md", ".pdf", ".png", ".jpg", ".jpeg", ".mid" };

    bool isOneOf (const juce::StringArray& types, const juce::String& fileName)
    {
        return std::any_of (types.begin(), types.end(), [&fileName] (const juce::String& type) { return fileName.endsWithIgnoreCase (type); });
    }
    bool isPackFileType (const juce::String& fileName) { return isOneOf (soundFileTypes, fileName) || isOneOf (otherFileTypes, fileName); }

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
        pack.website = safeWebsite (text (manifest, "website"));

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
        pack.numWavetables = (int) wavetables::inPack (dir).size();
        pack.isOnePatch = text (manifest, "kind") == "patch" && pack.patches.size() == 1;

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

    /** Whether there's a patch, a pack.json or a pack file in a folder, or in the folders in it. */
    bool hasPatches (const juce::File& dir, int depth = 0)
    {
        if (dir.getNumberOfChildFiles (juce::File::findFiles, "*" + fileExtension) > 0 || readManifest (dir).isObject())
            return true;
        for (const auto& f : children (dir, juce::File::findFiles, "*.json"))
            if (patches::looksLikePatch (f))
                return true;
        if (depth < maxDepth)
            for (const auto& d : children (dir, juce::File::findDirectories))
                if (! d.isSymbolicLink() && hasPatches (d, depth + 1))
                    return true;
        return false;
    }

    juce::String folderNameFor (const juce::String& packName)
    {
        // A dot at the start hides a folder; Windows drops dots and spaces from the end.
        return juce::File::createLegalFileName (packName).trimCharactersAtStart (". ").trimCharactersAtEnd (". ");
    }

    /** For a pack whose name is taken by one of someone else's. */
    juce::String folderNameWithMaker (const juce::String& packName, const juce::String& author)
    {
        return folderNameFor (packName + " (" + author + ")");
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

    std::set<juce::String> dealtWith; // files that were waiting(), this session

    /** This file as it is now: a new download with the same name is another one. */
    juce::String versionOf (const juce::File& f)
    {
        return f.getFullPathName() + "|" + juce::String (f.getSize()) + "|" + juce::String (f.getLastModificationTime().toMilliseconds());
    }

    juce::String noPatchesIn (const juce::File& source)
    {
        return "There are no Gallium patches in \"" + source.getFileName() + "\".";
    }

    /** A zip's entries by where they go: the wavetables among its WAV files, and anything to read that came with them. */
    struct Wavetables
    {
        std::vector<std::pair<int, juce::String>> tables, documents;
        int numWavFiles = 0;
    };

    Wavetables wavetablesIn (juce::ZipFile& zip)
    {
        const juce::StringArray toRead { ".txt", ".md", ".pdf", ".rtf" };
        Wavetables found;
        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            const auto path = safePath (zip.getEntry (i)->filename);
            if (path.isEmpty() || zip.getEntry (i)->isSymbolicLink)
                continue;
            if (isOneOf (toRead, path))
                found.documents.emplace_back (i, path);
            if (! path.endsWithIgnoreCase (".wav"))
                continue;
            ++found.numWavFiles;
            if (const std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i)); in != nullptr && wavetables::looksLikeWavetable (*in))
                found.tables.emplace_back (i, path);
            if (found.numWavFiles == 200 && found.tables.size() < 100)
                break; // somebody's sample library: that's enough of it
        }
        return found;
    }

    void addText (juce::ZipFile::Builder& zip, const juce::String& path, const juce::String& content)
    {
        zip.addEntry (std::make_unique<juce::MemoryInputStream> (content.toRawUTF8(), content.getNumBytesAsUTF8(), true), 9, path, juce::Time::getCurrentTime());
    }

    void addSounds (juce::ZipFile::Builder& zip, const sounds::Files& files)
    {
        for (const auto& [path, sound] : files)
            if (auto in = sound->read())
                zip.addEntry (std::move (in), 6, path, juce::Time::getCurrentTime());
    }

    juce::Result writeZip (juce::ZipFile::Builder& zip, const juce::File& file)
    {
        // Written beside it first, so a failure leaves any earlier file alone.
        juce::TemporaryFile temp (file);
        bool written = false;
        {
            juce::FileOutputStream out (temp.getFile());
            written = out.openedOk() && zip.writeToStream (out, nullptr) && (out.flush(), ! out.getStatus().failed());
        }
        return written && temp.overwriteTargetFileWithTemporary()
                 ? juce::Result::ok()
                 : juce::Result::fail ("Couldn't write \"" + file.getFullPathName() + "\". Check that you can save to that folder.");
    }

    juce::String cantWriteTo (const juce::File& dir)
    {
        return "Gallium can't write to your packs folder, " + dir.getFullPathName()
                 + ". Check that it's allowed to, or choose another folder in Settings, under Files.";
    }
}

//==============================================================================
juce::String safeWebsite (const juce::String& address)
{
    // No $ or quotes, since on Linux JUCE opens it through a shell, and nothing
    // before an @, which looks like the site it goes to but isn't.
    const juce::String start { "https://" };
    const auto site = address.substring (start.length()).initialSectionNotContaining ("/?#");
    const bool plain = address.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~:/?#[]@!&()*+,;=%");
    return address.startsWith (start) && plain && site.containsChar ('.') && ! site.containsChar ('@') ? address : juce::String();
}

juce::String Pack::describe() const
{
    return name + (packVersion.isNotEmpty() ? " " + packVersion : juce::String())
                + (author.isNotEmpty() ? " by " + author : juce::String());
}

juce::String describeContents (int numPatches, int numWavetables)
{
    const auto count = [] (int n, const juce::String& what) { return juce::String (n) + " " + what + (n == 1 ? "" : what.endsWith ("ch") ? "es" : "s"); };
    if (numWavetables == 0)
        return count (numPatches, "patch");
    return (numPatches > 0 ? count (numPatches, "patch") + " and " : juce::String()) + count (numWavetables, "wavetable");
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
        if (pack.isEmpty() && ! readManifest (dir).isObject())
            continue; // some other folder
        pack.name = dir.getFileName();
        nameList (pack);
        list.push_back (std::move (pack));
    }
    return list;
}

bool mightHoldPacks (const juce::File& file)
{
    if (! file.isDirectory())
        return file.hasFileExtension (fileExtension) || file.hasFileExtension (".zip");

    // In it, or in the folders in it: a quick look, not a search.
    const auto has = [] (const juce::File& dir) { return dir.getNumberOfChildFiles (juce::File::findFiles, "*.json;*" + fileExtension) > 0; };
    const auto inside = children (file, juce::File::findDirectories);
    return has (file) || std::any_of (inside.begin(), inside.begin() + juce::jmin (20, (int) inside.size()), has);
}

juce::Array<juce::File> waiting()
{
    juce::Array<juce::File> files;
    for (const auto& dir : { folder(), patches::userFolder() })
        for (const auto& f : children (dir, juce::File::findFiles, "*" + fileExtension))
        {
            const auto age = (juce::Time::getCurrentTime() - f.getLastModificationTime()).inSeconds();
            const bool stillBeingCopied = age >= 0.0 && age < 2.0;
            if (! stillBeingCopied && dealtWith.count (versionOf (f)) == 0)
                files.addIfNotAlreadyThere (f);
        }
    return files;
}

void putAway (const juce::File& file, bool wasAdded)
{
    if (file.getParentDirectory() != folder() && file.getParentDirectory() != patches::userFolder())
        return;

    dealtWith.insert (versionOf (file)); // also in case it can't be moved
    const auto added = folder().getChildFile (addedFilesName);
    if (wasAdded && added.createDirectory())
        file.moveFileTo (added.getChildFile (file.getFileName()));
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

    // Another drive, or (on Windows) a virus scanner looking into a file
    // that was only just written: copy, then delete what can be.
    if (from.copyDirectoryTo (to))
    {
        from.deleteRecursively();
        return true;
    }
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
        error = cantWriteTo (packsFolder);
        return;
    }
    // What an earlier one couldn't delete, or was closed in the middle of.
    for (const auto& old : packsFolder.findChildFiles (juce::File::findDirectories, false, stagingName + "*"))
        if (juce::Time::getCurrentTime() - old.getLastModificationTime() > juce::RelativeTime::hours (1))
            old.deleteRecursively();
    staging = packsFolder.getNonexistentChildFile (stagingName, {}, false);

    const auto name = source.isDirectory() ? source.getFileName() : source.getFileNameWithoutExtension();
    const auto first = staging.getChildFile (juce::String (++stagedFolders));
    if (! unpack (source, first))
        return;

    collect (first, name, 0);
    if (packs.empty() && error.isEmpty())
        error = noPatchesIn (source);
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
        error = cantWriteTo (folder());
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
        if (! hasPatches (source))
        {
            error = noPatchesIn (source);
            return false;
        }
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

    // Patches and packs first: without any there's nothing to add, and
    // somebody's sample library isn't unpacked just to find that out.
    for (const bool patchesNow : { true, false })
    {
        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            const auto& entry = *zip.getEntry (i);
            const auto path = safePath (entry.filename);
            const bool isPatchOrPack = path.endsWithIgnoreCase (".json") || path.endsWithIgnoreCase (fileExtension);
            if (path.isEmpty() || ! wanted (path) || isPatchOrPack != patchesNow || entry.isSymbolicLink)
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
        if (patchesNow && ! hasPatches (target))
        {
            error = noPatchesIn (source);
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

    // Someone else's pack can have the same name: keep both.
    if (pack.author.isNotEmpty())
    {
        const auto isSomeoneElses = [&pack] (const juce::String& author) { return author.isNotEmpty() && ! author.equalsIgnoreCase (pack.author); };
        const auto withMaker = folderNameWithMaker (pack.name, pack.author);
        bool taken = isSomeoneElses (text (readManifest (folder().getChildFile (pack.name)), "author"))
                  || folder().getChildFile (withMaker).isDirectory(); // where it went last time
        for (const auto& p : packs)
            taken = taken || (p.name == pack.name && isSomeoneElses (p.author));
        if (taken)
            pack.name = withMaker;
    }

    if ((int) readManifest (pack.folder).getProperty ("version", 0) > packFormatVersion)
    {
        error = "\"" + pack.name + "\" was made for a newer version of Gallium. Update Gallium to add it.";
        return;
    }
    if (pack.isEmpty())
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

bool Unpacked::isInstalled (size_t index) const
{
    const auto& pack = packs[index];
    const auto target = folder().getChildFile (pack.name);
    const auto files = pack.folder.findChildFiles (juce::File::findFiles, true);
    return target.isDirectory() && std::all_of (files.begin(), files.end(), [&] (const juce::File& f)
    {
        return f.hasIdenticalContentTo (target.getChildFile (f.getRelativePathFrom (pack.folder)));
    });
}

juce::Result Unpacked::install (size_t index)
{
    auto& pack = packs[index];
    const auto target = folder().getChildFile (pack.name);
    if (target.exists() && ! target.moveToTrash())
        return juce::Result::fail ("The \"" + pack.name + "\" you already have couldn't be moved to the " + trashName + ". "
                                   "Something may be using a file in it.");
    if (! moveFolder (pack.folder, target))
        return juce::Result::fail (cantWriteTo (folder()));
    pack.folder = target;
    return juce::Result::ok();
}

//==============================================================================
bool holdsWavetables (const juce::File& zipFile)
{
    if (zipFile.isDirectory())
        return false;
    juce::ZipFile zip (zipFile);
    const auto found = wavetablesIn (zip);
    return 2 * (int) found.tables.size() > found.numWavFiles;
}

juce::Result addWavetables (const juce::File& zipFile, juce::String& folderName, int& numAdded)
{
    juce::ZipFile zip (zipFile);
    const auto found = wavetablesIn (zip);

    // Zipping a folder often puts that one folder in the zip: then that's what it's called.
    folderName = zipFile.getFileNameWithoutExtension();
    auto all = found.tables;
    all.insert (all.end(), found.documents.begin(), found.documents.end());
    for (;;)
    {
        const auto first = all.empty() ? juce::String() : all.front().second.upToFirstOccurrenceOf ("/", true, false);
        if (! first.endsWithChar ('/') || ! std::all_of (all.begin(), all.end(), [&first] (const auto& entry) { return entry.second.startsWith (first); }))
            break;
        if (const auto name = first.dropLastCharacters (1); ! name.equalsIgnoreCase ("Wavetables"))
            folderName = name;
        for (auto& entry : all)
            entry.second = entry.second.substring (first.length());
    }
    folderName = folderNameFor (folderName).isNotEmpty() ? folderNameFor (folderName) : juce::String ("Added wavetables");

    const auto folder = sounds::folder (sounds::Kind::wavetable).getChildFile (folderName);
    numAdded = 0;
    for (const auto& [index, path] : all)
    {
        const std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (index));
        const auto size = zip.getEntry (index)->uncompressedSize;
        juce::MemoryBlock contents;
        if (in == nullptr || size > sounds::maxKept || (juce::int64) in->readIntoMemoryBlock (contents, (std::ptrdiff_t) size + 1) != size)
            return juce::Result::fail ("\"" + zipFile.getFileName() + "\" is damaged: \"" + path + "\" in it couldn't be read. If you downloaded it, download it again.");

        auto to = folder.getChildFile (path);
        const auto isSame = [&to, &contents] { juce::MemoryBlock there; return to.loadFileAsData (there) && there == contents; };
        if (to.existsAsFile() && ! isSame())
            to = to.getNonexistentSibling (false);
        if (! to.isAChildOf (folder) || ! to.getParentDirectory().createDirectory() || ! (to.existsAsFile() || to.replaceWithData (contents.getData(), contents.getSize())))
            return juce::Result::fail ("Couldn't write \"" + to.getFileName() + "\" to your Wavetables folder. Is the disk full?");
        numAdded += path.endsWithIgnoreCase (".wav") ? 1 : 0;
    }
    return juce::Result::ok();
}

//==============================================================================
juce::Result exportTo (const Pack& pack, const juce::File& file, juce::StringArray& missing)
{
    // The folder as it is now, whatever the list showed.
    const auto now = readPack (pack.folder);
    if (now.isEmpty())
        return juce::Result::fail ("\"" + pack.name + "\" has no patches in it.");

    // What pack.json already says stays; the patches and wavetables are listed afresh.
    auto manifest = readManifest (pack.folder);
    if (! manifest.isObject())
        manifest = juce::var (new juce::DynamicObject());
    auto* root = manifest.getDynamicObject();
    root->setProperty ("format", "gallium-pack");
    root->setProperty ("version", juce::jmax (1, (int) manifest.getProperty ("version", 1)));
    const auto name = text (manifest, "name");
    if (name.isEmpty() || (folderNameFor (name) != pack.name && folderNameWithMaker (name, text (manifest, "author")) != pack.name))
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

    juce::Array<juce::var> tables;
    for (const auto& t : wavetables::inPack (pack.folder))
    {
        auto* e = new juce::DynamicObject();
        tables.add (juce::var (e));
        e->setProperty ("file", relativePath (t.file, pack.folder));
        if (t.name != t.file.getFileNameWithoutExtension())
            e->setProperty ("name", t.name);
        if (t.category.isNotEmpty())
            e->setProperty ("category", t.category);
        if (t.description.isNotEmpty())
            e->setProperty ("description", t.description);
    }
    if (! tables.isEmpty())
        root->setProperty ("wavetables", tables);

    juce::ZipFile::Builder zip;
    sounds::Files elsewhere;
    addText (zip, manifestName, juce::JSON::toString (manifest));

    // The patches, and what goes with them -- but not the project folders Save writes.
    std::function<void (const juce::File&, int)> addFolder = [&] (const juce::File& dir, int depth)
    {
        for (const auto& f : children (dir, juce::File::findFiles))
        {
            const bool json = f.hasFileExtension (".json");
            if (f.isSymbolicLink() || ! (json ? patchFiles.count (f.getFullPathName()) > 0 : isPackFileType (f.getFileName())))
                continue;
            auto patch = json ? juce::JSON::parse (f.loadFileAsString()) : juce::var();
            if (json && sounds::prepareForPack (patch, dir, pack.folder, elsewhere, missing))
                addText (zip, relativePath (f, pack.folder), juce::JSON::toString (patch));
            else
                zip.addFile (f, 9, relativePath (f, pack.folder));
        }
        if (depth < maxDepth)
            for (const auto& d : children (dir, juce::File::findDirectories))
                if (! isProjectFolder (d) && ! d.isSymbolicLink())
                    addFolder (d, depth + 1);
    };
    addFolder (pack.folder, 0);

    addSounds (zip, elsewhere);
    return writeZip (zip, file);
}

juce::Result writePatch (const juce::File& file, const juce::String& name, const juce::String& patchText, const sounds::Files& sounds)
{
    const auto fileName = folderNameFor (name).isEmpty() ? juce::String ("Patch") : folderNameFor (name);

    auto* entry = new juce::DynamicObject();
    entry->setProperty ("file", fileName + ".json");
    if (fileName != name)
        entry->setProperty ("name", name);
    juce::DynamicObject::Ptr manifest = new juce::DynamicObject();
    manifest->setProperty ("format", "gallium-pack");
    manifest->setProperty ("version", 1);
    manifest->setProperty ("name", name);
    manifest->setProperty ("kind", "patch");
    manifest->setProperty ("patches", juce::Array<juce::var> { juce::var (entry) });

    juce::ZipFile::Builder zip;
    addText (zip, manifestName, juce::JSON::toString (juce::var (manifest.get())));
    addText (zip, fileName + ".json", patchText);
    addSounds (zip, sounds);
    return writeZip (zip, file);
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

void useOwnSamples (juce::var& patch, const juce::File& patchFolder)
{
    const auto packsFolder = folder();
    if (! patchFolder.isAChildOf (packsFolder))
        return;
    const auto packName = relativePath (patchFolder, packsFolder).upToFirstOccurrenceOf ("/", false, false);

    const std::function<void (juce::var&)> lookIn = [&] (juce::var& v)
    {
        if (auto* items = v.getArray())
            for (auto& item : *items)
                lookIn (item);

        if (auto* object = v.getDynamicObject())
        {
            auto& properties = object->getProperties();
            for (int i = 0; i < properties.size(); ++i)
            {
                auto& value = *properties.getVarPointerAt (i);
                if (const auto key = properties.getName (i).toString(); key != "packsample" && key != "packtable")
                {
                    lookIn (value);
                    continue;
                }
                const auto here = packName + "/" + value.toString().fromFirstOccurrenceOf ("/", false, false);
                if (fileFor (here).existsAsFile())
                    value = here;
            }
        }
    };
    lookIn (patch);
}

} // namespace gallium::packs
