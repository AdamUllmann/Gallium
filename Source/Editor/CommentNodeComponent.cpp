#include "CommentNodeComponent.h"
#include "Skin.h"

namespace gallium::editor
{

CommentNodeComponent::CommentNodeComponent (gallium::CommentNode& commentNode)
    : NodeComponent (commentNode), comment (commentNode)
{
    nodeWidth = 260;
    minHeight = 60; // one line

    const auto& c = gallium::skin::get().colours;
    editor.setMultiLine (true, true);
    editor.setReturnKeyStartsNewLine (true);
    editor.setScrollbarsShown (true);
    editor.setFont (juce::Font (juce::FontOptions (16.0f))); // for reading, often zoomed out a little
    editor.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    editor.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    editor.setColour (juce::TextEditor::focusedOutlineColourId, c.textDim);
    editor.setColour (juce::TextEditor::textColourId, c.text);
    editor.setTextToShowWhenEmpty ("Type a note: what this part does, or why", c.textDim);
    editor.setText (comment.text, juce::dontSendNotification);
    editor.onTextChange = [this] { comment.text = editor.getText(); };
    editor.onEscapeKey = [this] { editor.unfocusAllComponents(); };
    addAndMakeVisible (editor);

    resizeGrip.onResize = [this] (int newWidth, int newHeight) { setEditorSize (newWidth, newHeight); };
    addAndMakeVisible (resizeGrip);

    updateSize();
}

void CommentNodeComponent::startTyping()
{
    editor.grabKeyboardFocus();
}

void CommentNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    resizeGrip.setBounds (getWidth() - 14, getHeight() - 14, 14, 14);
    editor.setBounds (area.reduced (6, 2).withTrimmedBottom (8));

    // Once a TextEditor has a scrollbar, the scrollbar's own width can keep it
    // there: narrower text needs one more line. So lay the text out without
    // one first, and only add it if the text really doesn't fit.
    editor.setScrollbarsShown (false);
    editor.setScrollbarsShown (true);
}

} // namespace gallium::editor
