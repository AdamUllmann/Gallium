#include "DragOutButton.h"

namespace gallium::editor
{

juce::File DragOutButton::folder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Gallium").getChildFile ("Recordings");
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
    const auto file = folder().getNonexistentChildFile (juce::File::createLegalFileName (getName != nullptr ? getName() : juce::String ("Gallium")), ".wav");
    if (write (file))
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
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

    const auto start = folder().getNonexistentChildFile (juce::File::createLegalFileName (getName != nullptr ? getName() : juce::String ("Gallium")), ".wav");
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
