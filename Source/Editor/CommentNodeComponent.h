#pragma once

#include "NodeComponent.h"
#include "NodeResizeGrip.h"
#include "../Nodes/CommentNode.h"

namespace gallium::editor
{

/** A Comment node: a text box to type notes into, resized from its corner. */
class CommentNodeComponent : public NodeComponent
{
public:
    explicit CommentNodeComponent (gallium::CommentNode& commentNode);

    /** Puts the text cursor in the comment. */
    void startTyping();

protected:
    int getExtraContentHeight() const override { return 110; }
    void layoutExtraContent (juce::Rectangle<int> area) override;
    int getVisibleInputCount() const override { return 0; }
    int getVisibleOutputCount() const override { return 0; }
    juce::String getOverviewText() const override   { return editor.isEmpty() ? getTitleText() : editor.getText(); }
    bool isOverviewTextProse() const override       { return ! editor.isEmpty(); }

private:
    void lookAndFeelChanged() override;
    void useSkinColours();

    /** A long comment scrolls its own text, but not while the canvas is being
        scrolled and the comment only happens to pass under the pointer. */
    class Editor : public juce::TextEditor
    {
    public:
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    };

    gallium::CommentNode& comment;
    Editor editor;
    NodeResizeGrip resizeGrip;
};

} // namespace gallium::editor
