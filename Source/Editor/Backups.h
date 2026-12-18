#pragma once

#include <JuceHeader.h>

namespace gallium::editor::backups
{

/*
    Automatic backups of the patch you're working on (Settings > Editing >
    "Back up your work"), so a crash or a mistake doesn't lose it. Every few
    minutes, while Gallium's window is open and the patch has changed since
    the last backup -- and once more when the window closes -- the editor
    writes the whole project to a new file here. Each is a project Load can
    open. They never touch your own files.

    Old backups are deleted: those over two weeks old, and all but the
    newest 200.
*/

/** Documents/Gallium/Autosave, or the folder chosen instead (Settings > Files). */
juce::File folder();

/** Writes `projectText` as a new backup named after the project, and
    deletes old ones. Returns the file, or a default File if it couldn't be
    written. */
juce::File write (const juce::String& projectName, const juce::String& projectText);

/** The choices for how often, in minutes; 0 is off. */
inline constexpr int intervals[] { 0, 1, 2, 5, 10, 15 };

} // namespace gallium::editor::backups
