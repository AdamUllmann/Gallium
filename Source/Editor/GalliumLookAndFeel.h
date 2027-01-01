#pragma once

#include <JuceHeader.h>

#include <array>
#include <map>

namespace gallium::skin { struct Skin; }

namespace gallium::editor
{

/** Height reserved at the top of a slider that has a caption. Part of the
    layout -- node components size their slider rows with it -- so it's
    the same in every skin. */
inline constexpr int sliderCaptionHeight = 10;

/** A caption over something that isn't a slider, looking like theirs. */
void drawCaption (juce::Graphics& g, const juce::String& caption, juce::Rectangle<int> area);

/** Gives a slider a small caption naming what it controls ("Freq", "Res"),
    drawn above its value box (or above the knob, for a rotary slider with
    its value box below). The slider's bounds must include
    sliderCaptionHeight extra pixels at the top for it. */
void setSliderCaption (juce::Slider& slider, const juce::String& caption);

/**
    Draws JUCE's standard widgets -- knobs, sliders, buttons, text boxes,
    checkboxes, drop-downs, menus, scrollbars, tooltips -- from the active
    skin (see Skin.h).

    Only drawing is overridden. Every widget keeps the size, hit area and
    behaviour LookAndFeel_V4 gives it: a knob is drawn in the same circle,
    a slider's thumb sits at the same position, a checkbox's box and a
    drop-down's arrow occupy the same rectangles, and menu items are the
    same height.

    Components can ask for a variant through their properties:
      - "skinRole" on a button: "primary", "delete", "swatch", "open", "current",
        "toolbar" (borderless, with an optional icon; tinted while toggled on),
        "crumb" / "crumbCurrent" (breadcrumb parts: plain text, the current one bright),
        "addTile" (a dashed outline, for "add another" placeholders)
      - "icon" on a toolbar button: "sidebar", "new", "open", "save" or "gear"
      - "textColour" on a button: the key of a skin colour for its text or icon, when it isn't the usual one
      - "onTitle" on a delete button: it's in a node's title bar
      - "skinColour" on a label: the key of a skin colour for its text ("textDim", ...)
      - "caption" on a slider: see setSliderCaption()
      - "fontSize" on a drop-down: its text size, when the default (which grows with its height) is too big
      - "knobPadding" on a rotary slider: space around the knob in px (LookAndFeel_V4's 10 by default)
      - "roomInBox" on a slider: what its value box leaves free at the right, in px (for a UnitBox)
      - "boxColour" on a slider or a drop-down: the key of a skin colour for what's in its box, when that isn't its usual number or name
*/
class GalliumLookAndFeel : public juce::LookAndFeel_V4
{
public:
    /** The size of body text: drop-downs, checkboxes, the settings' labels. Ports are 12.5, captions shape.captionFontSize. */
    static constexpr float bodyFontSize = 13.5f;

    GalliumLookAndFeel();

    /** Takes the skin's colours and font. Font problems are added to `warnings`. */
    void applySkin (const skin::Skin& skin, juce::StringArray& warnings);

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPosProportional,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    juce::Slider::SliderLayout getSliderLayout (juce::Slider&) override;

    juce::Font getLabelFont (juce::Label&) override;
    juce::BorderSize<int> getLabelBorderSize (juce::Label&) override;
    void drawLabel (juce::Graphics&, juce::Label&) override;
    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool isMouseOverButton, bool isButtonDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool isMouseOverButton, bool isButtonDown) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawTickBox (juce::Graphics&, juce::Component&, float x, float y, float w, float h,
                      bool ticked, bool isEnabled, bool isMouseOverButton, bool isButtonDown) override;

    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                            bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                            const juce::String& shortcutKeyText, const juce::Drawable* icon,
                            const juce::Colour* textColour) override;
    void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>& area, const juce::String& sectionName) override;

    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool isScrollbarVertical,
                        int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown) override;
    void drawTreeviewPlusMinusBox (juce::Graphics&, const juce::Rectangle<float>& area, juce::Colour backgroundColour,
                                   bool isOpen, bool isMouseOver) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;
    void drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics&, const juce::Path& outline, juce::Image& cachedShadow) override;
    void drawCornerResizer (juce::Graphics&, int w, int h, bool isMouseOver, bool isMouseDragging) override;

private:
    void drawSliderCaption (juce::Graphics&, juce::Slider&);
    void drawToolbarIcon (juce::Graphics&, const juce::String& icon, juce::Rectangle<float> area, juce::Colour);

    juce::Typeface::Ptr interRegular, interSemiBold, interItalic;  // built in, loaded once

    // The other built-in families (skin::builtInFontFamilies()), loaded the first time a skin uses one.
    struct BuiltInFace { juce::Typeface::Ptr regular, bold, italic; };
    std::map<juce::String, BuiltInFace> builtInFaces;
    const BuiltInFace* builtInFace (const juce::String& family);
    juce::Typeface::Ptr regular, bold, italic;                     // the active skin's; null = use `family`
    juce::String family;                                           // an installed family, or empty for the platform default

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GalliumLookAndFeel)
};

} // namespace gallium::editor
