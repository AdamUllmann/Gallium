#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

/*
    Skins: everything about how Gallium looks, apart from where things are.

    A skin is a JSON file (format "gallium-skin"). It sets colours, corner
    radii, line widths, the font, and a few drawing styles (how knobs,
    slider thumbs, node titles, ports, the canvas grid and delete buttons
    are drawn). It never moves or resizes anything: every control keeps
    the bounds the layout code gives it, whatever skin is active.

    Every key is optional. A skin starts from the built-in default ("Dark"),
    or from the skin named by its "base" key, and changes only the keys it
    gives. docs/manual/SKINS.md lists every key.

    Each key is declared once, in the tables below; reading, writing, the
    "new skin from current" file and the docs all come from these tables.
*/

namespace gallium::skin
{

// X (key, default ARGB, description). The defaults are the "Dark" skin.
#define GALLIUM_SKIN_COLOURS(X) \
    X (window,             0xff1b1b1f, "Window background, behind the toolbar and panels") \
    X (canvas,             0xff141417, "Node canvas background") \
    X (grid,               0xff2a2a33, "Canvas grid dots or lines") \
    X (gridMajor,          0xff383843, "Every Nth grid dot or line (see shape.gridMajorEvery)") \
    X (panel,              0xff1c1c22, "Macro bar and graph explorer background") \
    X (panelBorder,        0xff333340, "Edges of the macro bar and explorer") \
    X (card,               0xff26262d, "Macro cards in the macro bar") \
    X (text,               0xffeeeef2, "Main text, and the faint logo behind the canvas") \
    X (textSecondary,      0xffc4c4cc, "Port names, captions, secondary text") \
    X (textDim,            0xff85858f, "Hints, status text, section headers, knob and slider captions") \
    X (accent,             0xff4fa3e0, "Focus outlines, ticked checkboxes, accents") \
    X (accentText,         0xffffffff, "Text drawn on an accent-coloured fill") \
    X (warning,            0xffe0a030, "\"modified\" markers, warnings") \
    X (danger,             0xffe5534b, "Errors, delete-button hover") \
    X (highlight,          0xff2f4a66, "Selected explorer row, current breadcrumb") \
    X (selection,          0xff4fa3e0, "Selected node outline and the drag-select box") \
    X (button,             0xff2e2e36, "Button fill") \
    X (buttonBorder,       0xff5a5a66, "Button outline") \
    X (buttonText,         0xffe6e6ec, "Button text") \
    X (buttonOn,           0xff3b77a8, "Toggle buttons that are on (Graphs, sync buttons, Link)") \
    X (buttonPrimary,      0xff2f6798, "The main action in a view (Save and apply, dialog confirm)") \
    X (subgraphButton,     0xff63384a, "A subgraph node's Open button") \
    X (field,              0xff18181d, "Text boxes, value boxes and drop-downs") \
    X (fieldBorder,        0xff45454f, "Text box outline") \
    X (track,              0xff3a3a45, "Slider track, knob track") \
    X (value,              0xff4fa3e0, "Slider fill and knob value arc") \
    X (knob,               0xff3c3c46, "Knob cap") \
    X (knobPointer,        0xffffffff, "Knob pointer (the end dot on an arc knob)") \
    X (thumb,              0xffe8e8ee, "Slider thumb") \
    X (toggle,             0xff242430, "Segmented selector background (LP/HP/BP, Scope/Spectrum/Vector)") \
    X (toggleSelected,     0xff4fa3e0, "Selected segment") \
    X (toggleText,         0xffb4b4be, "Unselected segment text") \
    X (toggleTextSelected, 0xffffffff, "Selected segment text") \
    X (nodeBody,           0xff2a2a32, "Node body") \
    X (nodeTitle,          0xff3c3c46, "Node title bar") \
    X (nodeTitleText,      0xffffffff, "Node title text") \
    X (nodeBorder,         0xff50505c, "Node outline") \
    X (shadow,             0xff000000, "Shadow colour under nodes and dialogs (strength: shape.shadow)") \
    X (portIn,             0xffe0a030, "Input port dots") \
    X (portOut,            0xff4fa3e0, "Output port dots") \
    X (portMidi,           0xffb48cff, "MIDI sockets and outputs (square, to tell them apart from the round signal ones)") \
    X (cable,              0xff7fb3e0, "Cables") \
    X (cableLit,           0xffb8dcff, "A cable carrying quiet sound (up to -24 dB), or a value such as a frequency; see shape.cableIdle, and Settings to turn this off") \
    X (cableLoud,          0xfff2c14e, "A cable carrying a full-scale signal (0 dB); cables blend toward it from -24 dB") \
    X (cableHot,           0xffff5a4a, "A cable carrying sound louder than full scale (+6 dB and up), which would clip at Audio Out") \
    X (cableActive,        0xffffffff, "The cable being dragged") \
    X (cableMidi,          0xffb48cff, "A MIDI cable; it lights up while a note is held") \
    X (display,            0xff1c1c22, "Background of scopes, spectra, filter curves, waveforms") \
    X (displayBorder,      0xff3c3c46, "Display outline") \
    X (displayGrid,        0xff2e2e38, "Display grid lines") \
    X (displayText,        0xff8a8a96, "Display axis labels") \
    X (trace,              0xff4fa3e0, "Main trace: filter curve, spectrum, waveform, right scope channel") \
    X (traceAlt,           0xffe0a030, "Second trace: left scope channel") \
    X (traceVector,        0xff4fd0a0, "Vector (XY) scope trace") \
    X (playhead,           0xfff4f6fa, "The Sampler's playhead on its waveform") \
    X (menu,               0xff26262e, "Pop-up menu background") \
    X (menuBorder,         0xff45454f, "Pop-up menu outline") \
    X (menuHighlight,      0xff2f4a66, "Highlighted menu item") \
    X (menuText,           0xffeeeef2, "Menu text") \
    X (menuHeader,         0xff8a8a96, "Menu section headers") \
    X (tooltip,            0xff2a2a32, "Tooltip background") \
    X (scrollbar,          0xff4a4a55, "Scrollbar thumb") \
    X (overlay,            0xa6000000, "Dims the editor behind a dialog") \
    X (dialog,             0xff26262e, "Dialog card")

// Node title colours by category. X (key, default ARGB, description)
#define GALLIUM_SKIN_CATEGORIES(X) \
    X (source,   0xff4fa3e0, "Oscillator, Sampler") \
    X (process,  0xffb07cf0, "Filter, Shaper, Delay, Feedback") \
    X (utility,  0xff8d93a3, "Envelope, Random, Range, Math, Constant") \
    X (io,       0xff4fd0a0, "MIDI In, Arpeggiator, Audio to MIDI, Audio In/Out, Graph Input/Output") \
    X (display,  0xffe0a030, "Visualizer") \
    X (subgraph, 0xffe0507a, "Subgraph nodes")

// X (key, default, min, max, description)
#define GALLIUM_SKIN_SHAPE(X) \
    X (nodeCorner,      10.0f, 0.0f, 24.0f, "Node corner radius, px") \
    X (nodeBorder,       1.0f, 0.0f,  4.0f, "Node outline width, px") \
    X (controlCorner,    6.0f, 0.0f, 16.0f, "Button and card corner radius, px") \
    X (fieldCorner,      4.0f, 0.0f, 12.0f, "Text box, drop-down and display corner radius, px") \
    X (buttonBorder,     1.0f, 0.0f,  3.0f, "Button outline width, px") \
    X (lighting,         0.06f, 0.0f, 0.5f, "Top-to-bottom shading on buttons, knob caps and nodes (0 = flat)") \
    X (shadow,           0.45f, 0.0f, 1.0f, "Strength of the shadow under nodes and dialogs (0 = none)") \
    X (knobTrack,        0.17f, 0.05f, 0.5f, "Wheel and flat knobs: track width, as a fraction of the knob's radius") \
    X (knobGlow,         0.22f, 0.0f, 1.0f, "Wheel and flat knobs: glow around the value arc (0 = none)") \
    X (sliderTrack,      4.0f, 1.0f, 10.0f, "Slider track width, px") \
    X (cableWidth,       2.0f, 0.5f,  6.0f, "Cable width, px (Settings > Cable thickness scales it)") \
    X (cableOutline,     0.45f, 0.0f, 1.0f, "Dark outline under cables, so they read over nodes (0 = none)") \
    X (cableGlow,        0.14f, 0.0f, 1.0f, "Soft glow around cables (0 = none)") \
    X (cableIdle,        0.5f, 0.1f, 1.0f, "Opacity of a cable carrying no signal, so lit ones stand out (1 = no difference)") \
    X (cableLitGlow,     0.3f, 0.0f, 1.0f, "Extra glow on a cable carrying a signal (0 = none)") \
    X (gridDot,          2.0f, 0.5f,  5.0f, "Grid dot size or line width, px") \
    X (gridMajorEvery,   4.0f, 0.0f, 16.0f, "Every Nth grid dot or line uses gridMajor (0 = never)") \
    X (titleTint,        0.16f, 0.0f, 1.0f, "How strongly a node's category colour tints its title bar") \
    X (portHalo,         0.18f, 0.0f, 1.0f, "Faint ring around port dots") \
    X (toggleOutline,    0.0f, 0.0f,  3.0f, "Outline width around segmented selectors (0 = none)") \
    X (toggleGloss,      0.0f, 0.0f,  0.5f, "Shading on the selected segment (0 = flat)") \
    X (valueFontSize,   13.0f, 8.0f, 18.0f, "Largest font size for a knob or slider's value box; smaller boxes shrink it to fit") \
    X (captionFontSize, 11.0f, 6.0f, 11.0f, "Font size of the small name above a knob (see style.captions)")

enum class KnobStyle    { wheel, arc, flat, dial, dots, needle, pie };
enum class ThumbStyle   { raised, flat, bar, ring, diamond, fader, line };
enum class TitleStyle   { line, fill, plain, gradient, stripe, outline, dot };
enum class PortStyle    { ring, dot, square, diamond, bar, led };
enum class GridStyle    { dots, lines, none, crosses, graph, diagonal, staggered };
enum class ButtonStyle  { raised, flat, outline, pill, bevel, glass };
enum class CableStyle   { curve, straight, stepped, angled, sag };
enum class ToggleStyle  { pill, box, underline, outline, inset };
enum class DeleteStyle  { boxed, plain };
enum class CaptionStyle { upper, normal };

struct Skin
{
    juce::String name { "Dark" }, author { "Gallium" }, description;

    struct Font
    {
        juce::String family { "Inter" };      // a built-in family (builtInFontFamilies()), "System", or any installed font family
        juce::String file, boldFile, italicFile; // optional font files, relative to the skin file
        juce::String mono;                     // text view font family; empty = the platform's monospaced font
    } font;

    struct Colours
    {
       #define X(key, def, doc) juce::Colour key { (juce::uint32) def };
        GALLIUM_SKIN_COLOURS (X)
       #undef X
    } colours;

    struct Categories
    {
       #define X(key, def, doc) juce::Colour key { (juce::uint32) def };
        GALLIUM_SKIN_CATEGORIES (X)
       #undef X
    } categories;

    struct Shape
    {
       #define X(key, def, lo, hi, doc) float key { def };
        GALLIUM_SKIN_SHAPE (X)
       #undef X
    } shape;

    struct Style
    {
        KnobStyle knob { KnobStyle::wheel };
        ThumbStyle sliderThumb { ThumbStyle::raised };
        TitleStyle nodeTitle { TitleStyle::line };
        PortStyle ports { PortStyle::ring };
        GridStyle grid { GridStyle::dots };
        DeleteStyle deleteButton { DeleteStyle::plain };
        CaptionStyle captions { CaptionStyle::normal };
        ButtonStyle buttons { ButtonStyle::raised };
        CableStyle cables { CableStyle::curve };
        ToggleStyle toggles { ToggleStyle::pill };
    } style;

    /** The skin file this was read from (empty for a built-in skin). Font files are relative to it. */
    juce::File sourceFile;

    /** A colour by its JSON key ("textDim", "accent", ...), for components that name a colour role. */
    std::optional<juce::Colour> colourNamed (juce::StringRef key) const;

    /** The category colour for a node, by its display name. */
    juce::Colour categoryColourFor (const juce::String& nodeDisplayName) const;
};

//==============================================================================
/** Reads the keys present in `json` over `skin`. Problems (unknown keys, bad
    values) are added to `warnings` and otherwise skipped, so a typo in one
    key never discards the rest of a skin. "base" is not handled here --
    SkinManager resolves it before calling this. */
void applyJson (Skin& skin, const juce::var& json, juce::StringArray& warnings);

/** Every key, so a saved skin documents itself. */
juce::var toJson (const Skin& skin);

std::optional<juce::Colour> parseColour (const juce::String& text);
juce::String colourToString (juce::Colour colour);

/** Markdown tables of every key with its default and description (for docs/manual/SKINS.md). */
juce::String describeKeysAsMarkdown();

//==============================================================================
/** The active skin. Paint code reads it on every paint, so switching skins
    takes effect with a repaint. Message thread only. */
const Skin& get();

/** Called by SkinManager when the active skin changes (nullptr = default). */
void setActive (const Skin* skin);

//==============================================================================
// Drawing helpers shared by several components.

/** A point to drag on a graph: solid if it can be moved, hollow if a cable
    or macro has it, and with a glow while the mouse is on it (`active`). It's
    outlined in the graph's own colour, so it shows on a light display too. */
void drawGraphHandle (juce::Graphics&, juce::Point<float> centre, float radius, bool editable, bool active);

/** A port dot. `driven` false draws a hollow ring when the skin uses ring-style ports. */
void drawPortDot (juce::Graphics&, juce::Rectangle<float> bounds, juce::Colour colour, bool driven);

/** A MIDI socket or MIDI output: a small rounded square, hollow until
    something is plugged in (a socket) or always filled (an output). */
void drawMidiSocket (juce::Graphics&, juce::Rectangle<float> bounds, juce::Colour colour, bool filled);

/** A soft drop shadow under a rounded rectangle (nothing if the skin's shadow is 0). */
void drawShadow (juce::Graphics&, juce::Rectangle<float> area, float cornerRadius, float spread = 14.0f, float strength = 1.0f, int steps = 5);

/** The background and outline of a segmented selector, and its selected segment. */
void drawToggleTrack (juce::Graphics&, juce::Rectangle<float> bounds);
void drawToggleSelection (juce::Graphics&, juce::Rectangle<float> bounds);

/** The text colour of a selector's selected segment: toggleTextSelected on
    a filled segment, or the segment colour itself for the underline and
    outline styles, which leave the segment unfilled. */
juce::Colour toggleSelectedTextColour();

/** The fonts that come with Gallium, usable as font.family in any skin. */
const juce::StringArray& builtInFontFamilies();

/** A display's background (scopes, spectra, filter curves, waveforms) and its outline. */
void drawDisplayBackground (juce::Graphics&, juce::Rectangle<float> bounds, float cornerRadius);
void drawDisplayBorder (juce::Graphics&, juce::Rectangle<float> bounds, float cornerRadius);

/** A vertical fill shaded by the skin's lighting amount. */
void fillShaded (juce::Graphics&, const juce::Path& shape, juce::Rectangle<float> bounds, juce::Colour base, float amount);

/** How easy one is to see on the other: 1 (the same) to 21 (black and white). */
float contrast (juce::Colour a, juce::Colour b);

} // namespace gallium::skin
