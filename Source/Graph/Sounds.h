#pragma once

#include "../Nodes/SamplerNode.h"

#include <map>
#include <memory>
#include <vector>

/**
    The audio files patches play.

    A patch never holds audio, it names it: a Sampler's "file" is
    "my kick.wav". That's looked for beside the patch, then in the Sounds
    folder (Documents/Gallium/Sounds), so a patch stays something to read and
    write by hand, and works wherever the sound is. An Oscillator's wavetable
    is the same, with a folder of its own (Documents/Gallium/Wavetables).

    Where the audio itself goes:
      - Saving a patch copies each file it plays into the Sounds folder, just
        as it is, unless it's there or beside the patch already. A different
        file of that name is never touched: the new one becomes
        "my kick 2.wav" (prepareForFile()). So do sounds that were recorded
        in Gallium (Recordings.h), which have no file until then.
      - A pack, and a patch saved to share, carry theirs as files beside the
        patches (PackLibrary.h).
      - A host's project holds everything, so a song never needs a file from
        outside it: the audio goes under "sounds", after the patch (addTo()).
        Nobody reads that by hand.

    While a patch is open, each sound goes by what's in it: a Sampler writes
    its file as "my kick.wav|1f0c5a...", the name and the sound's id, so two
    files with one name are never mixed up, and a file that changes doesn't
    change a patch that's open. Those ids are in undo, copied nodes, backups
    and hosts' projects. They're never in a patch file or the text view.

    Like Recordings.h: one shelf for the whole process, which holds on to
    nothing. A sound lasts as long as a Sampler, a step of undo or a file
    being read uses it. Any thread but the audio thread.
*/
namespace gallium::sounds
{

/** What a file is for. Each has a folder of its own. */
enum class Kind { sound, wavetable };

using Audio = SamplerNode::LoadedSample;

/** An audio file, whole. */
struct Sound
{
    Sound();
    ~Sound();

    juce::String id;                    // 16 hex digits, made from what's in the file
    std::shared_ptr<const Audio> audio; // nullptr if this computer can't play that kind of file
    juce::int64 size = 0;
    bool tooBig = false;                // over maxKept: it isn't copied into projects

    /** What's in the file, to read: from the file itself if it's tooBig, and then nullptr if that's gone. */
    std::unique_ptr<juce::InputStream> read() const;

    /** Writes the same in base64 (not for one that's tooBig). Quick after the
        first time: some hosts save at every step of their undo. */
    void writeAsText (juce::OutputStream& out) const;

    struct Data;
    std::unique_ptr<Data> data;

    JUCE_DECLARE_NON_COPYABLE (Sound)
};

using Ptr = std::shared_ptr<const Sound>;

/** Holds on to a sound (or a recording: Recordings.h). */
using Held = std::shared_ptr<const void>;

/** A bigger file than this stays where it is, and a host's project says where.
    Twelve minutes of 24-bit stereo at 48 kHz fits. */
inline constexpr juce::int64 maxKept = 200 * 1024 * 1024;

/** Reads an audio file: nullptr if it isn't there or can't be read. */
Ptr open (const juce::File& file);

/** A sound from what's in a file. */
Ptr fromContents (juce::MemoryBlock&& contents);

/** The sound with that id, if anything still holds on to it, or it's still in a file it was read from. */
Ptr find (const juce::String& id);

/** What it plays, to give to a Sampler: whoever holds this holds the whole sound. */
std::shared_ptr<const Audio> audioOf (const Ptr& sound);

/** The same for a recording that was saved as a file (Recordings.h). */
std::shared_ptr<const Audio> recordingOf (const Ptr& sound);

/** A file with exactly that sound in it, if there's one we know of. */
juce::File fileOf (const juce::String& id);

//==============================================================================
/** Where they're kept: Documents/Gallium/Sounds, unless another folder was chosen (Settings > Files). Not made until something's saved there. */
juce::File folder (Kind kind);
juce::File defaultFolder (Kind kind);

/** File() for the default. Patches still find what was left in the `earlier` ones, and in the default. */
void setFolder (Kind kind, const juce::File& newFolder, std::vector<juce::File> earlier = {});

/** The files in one folder were moved to another. */
void moved (const juce::File& from, const juce::File& to);

/** The audio files in that folder, and in the folders in it ("Drums/kick.wav"), each folder's together. */
juce::StringArray namesInFolder (Kind kind);
juce::StringArray namesInFolder (const juce::File& folder);

/** Every type of audio file to offer: "*.wav;*.aif;...". */
juce::String filePatterns();

/** The file a patch in `patchFolder` means by `name`, or File() if there isn't
    one. A full path, which is what patches had until 0.1.5, is that file, or
    else one of the same name beside the patch: not in the Sounds folder,
    where it could well be some other sound. */
juce::File locate (Kind kind, const juce::String& name, const juce::File& patchFolder);

//==============================================================================
/** How a patch refers to a sound, in memory: "my kick.wav|1f0c5a...". */
struct Reference
{
    juce::String name;    // from its folder; for one that came with a pack, from the packs folder; or a full path nothing's at
    juce::String id;      // empty for one that couldn't be found
    bool inPack = false;

    juce::String toString() const { return id.isEmpty() ? name : name + "|" + id; }
    juce::String getFileName() const;
    static Reference fromString (const juce::String& text, bool inPack);
};

/** What a patch calls a file somebody picked. */
Reference referenceTo (Kind kind, const juce::File& file, const Ptr& sound);

/** The sound a reference means; `reference` gets its id if it had none. nullptr if it can't be found. */
Ptr fetch (Kind kind, Reference& reference, const juce::File& patchFolder = {});

/** Whether a patch file with this in it needs a Gallium that knows about the Sounds folder (0.1.5). */
bool isNewInFiles (const juce::String& file);

//==============================================================================
/** What the text view shows for each sound, and what that means. */
using Shown = std::map<juce::String, juce::String>;

/** Finds the files that a patch (JSON) names, and puts their ids in it. What
    can't be found stays as it is. Hold on to `held` until the Samplers exist. */
void resolve (juce::var& patch, const juce::File& patchFolder, std::vector<Held>& held, const Shown& shown = {});

/** Makes a patch fit to be a file in `patchFolder`: each sound in it is put
    where the patch will find it, and the ids go. `patchName` is what its
    recordings are called after. Changes `patch` itself. A sound that can't be
    put there keeps its id, so that addTo() puts it in the patch file instead,
    and `problems` says so: nothing's ever left out quietly. */
void prepareForFile (juce::var& patch, const juce::File& patchFolder, const juce::String& patchName, juce::StringArray& problems);

/** Files to go with a patch, by where they go: "Sounds/my kick.wav". */
using Files = std::map<juce::String, Ptr>;

/** Makes a patch fit to be sent to someone: each sound in it becomes a file to
    go beside it, in `files`. The names of ones that are missing here too are
    added to `missing`. */
void prepareToShare (juce::var& patch, const juce::String& patchName, Files& files, juce::StringArray& missing);

/** The same for a patch in a pack's folder, for the sounds that aren't in that
    folder. Whether it had to change the patch. */
bool prepareForPack (juce::var& patch, const juce::File& patchFolder, const juce::File& packFolder, Files& files, juce::StringArray& missing);

/** Before a folder that a patch came in goes: puts its big sounds, which are only
    ever played from a file, in the Sounds folder. Hold on to the result until
    the patch is open. */
std::vector<Held> keepBigOnes (const juce::File& patchFolder);

/** Makes a graph fit to read: names instead of ids. Where Gallium can't find
    a sound by its name yet, since the patch hasn't been saved, that's the full
    path of its file. */
Shown makeReadable (juce::var& graph);

//==============================================================================
/** The ids of the sounds a patch's text refers to. */
juce::StringArray idsIn (const juce::String& text);

/** Holds on to those: big ones only if they couldn't be read again. */
std::vector<Held> holdOn (const juce::StringArray& ids);

enum class Carry
{
    everything, // for a host's project
    whatsNeeded // for a backup or a copy: only what isn't in a file on this computer
};

/** The text of a project (a JSON object) with the sounds it uses in it, under "sounds". */
juce::String addTo (const juce::String& projectText, Carry carry);
void write (juce::OutputStream& out, const juce::String& projectText, Carry carry);

/** Reads what addTo() put there. Hold on to it until the Samplers that play them exist. */
std::vector<Held> fromVar (const juce::var& saved);

/** The same from the text itself, which it returns without them. JUCE's JSON
    would take seconds over a big one. */
juce::String takeFrom (const char* text, size_t size, std::vector<Held>& held);

} // namespace gallium::sounds
