#include "DragOutButton.h"

namespace gallium::editor
{

juce::File DragOutButton::folder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Gallium").getChildFile ("Recordings");
}

juce::File DragOutButton::newFile() const
{
    // createLegalFileName() takes out the #, which would make a D1 of a D#1.
    const juce::String sharp = juce::String::charToString (0xe000);
    const auto name = getName != nullptr ? getName() : juce::String ("Gallium");
    return folder().getNonexistentChildFile (juce::File::createLegalFileName (name.replace ("#", sharp)).replace (sharp, "#"), ".wav");
}

void DragOutButton::mouseDown (const juce::MouseEvent& e)
{
    dragged = false;
    juce::TextButton::mouseDown (e);
}

void DragOutButton::mouseDrag (const juce::MouseEvent& e)
{
    juce::TextButton::mouseDrag (e);
    if (dragged || e.getDistanceFromDragStart() < 6 || ! isEnabled() || writeTo == nullptr)
        return;

    dragged = true; // so letting go isn't a click as well
    const auto file = newFile();
    if (! write (file))
        return;
   #if JUCE_LINUX || JUCE_BSD
    const auto what = juce::URL (file).toString (false); // there it's handed over as a URL, and a path isn't made into a proper one
   #else
    const auto what = file.getFullPathName();
   #endif
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ what }, false, this);
}

bool DragOutButton::write (const juce::File& file)
{
    if (writeTo (file))
        return true;
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Couldn't write the file", file.getFullPathName(), {}, this);
    return false;
}

void DragOutButton::clicked()
{
    if (std::exchange (dragged, false) || writeTo == nullptr)
        return;

    const auto start = newFile();
    start.getParentDirectory().createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Save the sound as...", start, "*.wav");
    const juce::Component::SafePointer<DragOutButton> safeThis (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safeThis] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (safeThis != nullptr && file != juce::File())
            safeThis->write (file.withFileExtension ("wav"));
    });
}

} // namespace gallium::editor
