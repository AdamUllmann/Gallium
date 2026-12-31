#include "GalliumLookAndFeel.h"
#include "MacroLinkableSlider.h"
#include "Skin.h"
#include "GalliumBinaryData.h"

#include <utility>

namespace gallium::editor
{

namespace
{
    const skin::Skin& S() { return skin::get(); }

    /** `text`, unless it's hard to read on that background: then black or white. */
    juce::Colour readableOn (juce::Colour background, juce::Colour text)
    {
        const auto luminance = [] (juce::Colour c)
        {
            const auto linear = [] (float v) { return v <= 0.04f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
            return 0.2126f * linear (c.getFloatRed()) + 0.7152f * linear (c.getFloatGreen()) + 0.0722f * linear (c.getFloatBlue());
        };
        const float a = luminance (background) + 0.05f, b = luminance (text) + 0.05f;
        if (juce::jmax (a, b) / juce::jmin (a, b) >= 2.65f)
            return text;
        return a > 0.3f ? juce::Colours::black : juce::Colours::white;
    }

    juce::String roleOf (const juce::Component& c)
    {
        return c.getProperties().getWithDefault ("skinRole", juce::var()).toString();
    }

    juce::String captionOf (const juce::Component& c)
    {
        return c.getProperties().getWithDefault ("caption", juce::var()).toString();
    }

    bool isValueBox (const juce::Label& label)
    {
        return dynamic_cast<const juce::Slider*> (label.getParentComponent()) != nullptr;
    }

    /** What a value box leaves free at its right end, for the button its unit is on. */
    int roomInBox (const juce::Label& label)
    {
        return isValueBox (label) ? (int) label.getParentComponent()->getProperties().getWithDefault ("roomInBox", 0) : 0;
    }

    /** A rounded rectangle whose left or right corners can stay square, for buttons joined to a neighbour. */
    juce::Path roundedRect (juce::Rectangle<float> r, float corner, bool roundLeft, bool roundRight)
    {
        juce::Path p;
        p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), corner, corner,
                               roundLeft, roundRight, roundLeft, roundRight);
        return p;
    }

    /** Where a slider's or knob's fill starts, as a proportion of its
        length: from zero when its range runs from negative to positive
        (so - and + read as either side of the middle), otherwise from the
        start. A slider can set its own with the "fillFrom" property (a value). */
    float fillOrigin (juce::Slider& slider)
    {
        const auto& prop = slider.getProperties()["fillFrom"];
        double from;
        if (prop.isDouble() || prop.isInt() || prop.isInt64())
            from = (double) prop;
        else if (slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0)
            from = 0.0;
        else
            return 0.0f;

        from = juce::jlimit (slider.getMinimum(), slider.getMaximum(), from);
        return (float) juce::jlimit (0.0, 1.0, slider.valueToProportionOfLength (from));
    }

    juce::PathStrokeType roundStroke (float width)
    {
        return { width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded };
    }

    juce::Typeface::Ptr loadFontFile (const juce::File& file, juce::StringArray& warnings)
    {
        juce::MemoryBlock data;
        if (! file.existsAsFile() || ! file.loadFileAsData (data) || data.isEmpty())
        {
            warnings.add ("font file not found: " + file.getFullPathName());
            return nullptr;
        }

        auto tf = juce::Typeface::createSystemTypefaceFor (data.getData(), data.getSize());
        if (tf == nullptr)
            warnings.add ("couldn't load font file " + file.getFileName());
        return tf;
    }
}

namespace
{
    void useCaptionFont (juce::Graphics& g, bool isEnabled)
    {
        const auto& s = S();
        const bool upper = s.style.captions == skin::CaptionStyle::upper;
        auto font = juce::Font (juce::FontOptions (s.shape.captionFontSize, upper ? juce::Font::bold : juce::Font::plain));
        if (upper)
            font = font.withExtraKerningFactor (0.06f);

        g.setFont (font);
        g.setColour (s.colours.textDim.withMultipliedAlpha (isEnabled ? 1.0f : 0.6f));
    }
}

void drawCaption (juce::Graphics& g, const juce::String& caption, juce::Rectangle<int> area)
{
    useCaptionFont (g, true);
    g.drawText (S().style.captions == skin::CaptionStyle::upper ? caption.toUpperCase() : caption, area, juce::Justification::centredLeft, true);
}

void setSliderCaption (juce::Slider& slider, const juce::String& caption)
{
    if (captionOf (slider) == caption)
        return;

    slider.getProperties().set ("caption", caption);
    slider.resized(); // re-runs getSliderLayout()
    slider.repaint();
}

GalliumLookAndFeel::GalliumLookAndFeel()
{
    interRegular  = juce::Typeface::createSystemTypefaceFor (GalliumBinaryData::InterRegular_ttf,  GalliumBinaryData::InterRegular_ttfSize);
    interSemiBold = juce::Typeface::createSystemTypefaceFor (GalliumBinaryData::InterSemiBold_ttf, GalliumBinaryData::InterSemiBold_ttfSize);
    interItalic   = juce::Typeface::createSystemTypefaceFor (GalliumBinaryData::InterItalic_ttf,   GalliumBinaryData::InterItalic_ttfSize);
}

const GalliumLookAndFeel::BuiltInFace* GalliumLookAndFeel::builtInFace (const juce::String& wanted)
{
    // Each family's files in GalliumBinaryData, by the start of their resource names.
    static const std::map<juce::String, std::array<const char*, 3>> files {
        { "Rajdhani",         { "RajdhaniRegular_ttf",        "RajdhaniSemiBold_ttf",        nullptr } },
        { "Space Mono",       { "SpaceMonoRegular_ttf",       "SpaceMonoBold_ttf",           "SpaceMonoItalic_ttf" } },
        { "Silkscreen",       { "SilkscreenRegular_ttf",      "SilkscreenBold_ttf",          nullptr } },
        { "Barlow Condensed", { "BarlowCondensedRegular_ttf", "BarlowCondensedSemiBold_ttf", "BarlowCondensedItalic_ttf" } },
        { "Varela Round",     { "VarelaRoundRegular_ttf",     nullptr,                       nullptr } },
    };

    for (const auto& [name, names] : files)
    {
        if (! name.equalsIgnoreCase (wanted))
            continue;

        if (auto it = builtInFaces.find (name); it != builtInFaces.end())
            return &it->second;

        auto load = [] (const char* resource) -> juce::Typeface::Ptr
        {
            int size = 0;
            if (resource == nullptr)
                return nullptr;
            if (const auto* data = GalliumBinaryData::getNamedResource (resource, size))
                return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
            return nullptr;
        };

        BuiltInFace face;
        face.regular = load (names[0]);
        face.bold    = names[1] != nullptr ? load (names[1]) : face.regular;
        face.italic  = names[2] != nullptr ? load (names[2]) : face.regular;
        if (face.regular == nullptr)
            return nullptr;
        return &(builtInFaces[name] = face);
    }
    return nullptr;
}

void GalliumLookAndFeel::applySkin (const skin::Skin& s, juce::StringArray& warnings)
{
    // -- Font ------------------------------------------------------------------
    regular = bold = italic = nullptr;
    family = {};

    const auto& f = s.font;
    if (f.file.isNotEmpty() && s.sourceFile != juce::File())
    {
        regular = loadFontFile (s.sourceFile.getSiblingFile (f.file), warnings);
        bold    = f.boldFile.isNotEmpty()   ? loadFontFile (s.sourceFile.getSiblingFile (f.boldFile), warnings)   : regular;
        italic  = f.italicFile.isNotEmpty() ? loadFontFile (s.sourceFile.getSiblingFile (f.italicFile), warnings) : regular;
    }
    else if (f.file.isNotEmpty())
    {
        warnings.add ("font.file only works in a skin file in the skins folder");
    }

    if (regular == nullptr)
    {
        if (f.family.isEmpty() || f.family.equalsIgnoreCase ("Inter"))
        {
            regular = interRegular;
            bold = interSemiBold;
            italic = interItalic;
        }
        else if (const auto* face = builtInFace (f.family))
        {
            regular = face->regular;
            bold = face->bold;
            italic = face->italic;
        }
        else if (! f.family.equalsIgnoreCase ("System"))
        {
            if (! juce::Font::findAllTypefaceNames().contains (f.family, true))
                warnings.add ("font \"" + f.family + "\" isn't installed; using the system font");
            else
                family = f.family;
        }
    }

    // -- Colours of JUCE's own widgets ---------------------------------------------
    const auto& c = s.colours;

    setColourScheme ({ c.window, c.button, c.menu, c.fieldBorder, c.text,
                       c.button, c.accentText, c.menuHighlight, c.menuText });

    setColour (juce::ResizableWindow::backgroundColourId, c.window);
    setColour (juce::DocumentWindow::textColourId, c.text);

    setColour (juce::TextButton::buttonColourId, c.button);
    setColour (juce::TextButton::buttonOnColourId, c.buttonOn);
    setColour (juce::TextButton::textColourOffId, c.buttonText);
    setColour (juce::TextButton::textColourOnId, c.accentText);

    setColour (juce::ToggleButton::textColourId, c.text);
    setColour (juce::ToggleButton::tickColourId, c.accentText);
    setColour (juce::ToggleButton::tickDisabledColourId, c.fieldBorder);

    setColour (juce::Slider::backgroundColourId, c.track);
    setColour (juce::Slider::trackColourId, c.value);
    setColour (juce::Slider::thumbColourId, c.thumb);
    setColour (juce::Slider::rotarySliderFillColourId, c.value);
    setColour (juce::Slider::rotarySliderOutlineColourId, c.track);
    setColour (juce::Slider::textBoxTextColourId, c.text);
    setColour (juce::Slider::textBoxBackgroundColourId, c.field);
    setColour (juce::Slider::textBoxOutlineColourId, c.fieldBorder);
    setColour (juce::Slider::textBoxHighlightColourId, c.accent.withAlpha (0.4f));

    setColour (juce::Label::textColourId, c.text);
    setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textWhenEditingColourId, c.text);
    setColour (juce::Label::backgroundWhenEditingColourId, c.field);
    setColour (juce::Label::outlineWhenEditingColourId, c.accent);

    setColour (juce::TextEditor::backgroundColourId, c.field);
    setColour (juce::TextEditor::outlineColourId, c.fieldBorder);
    setColour (juce::TextEditor::focusedOutlineColourId, c.accent);
    setColour (juce::TextEditor::textColourId, c.text);
    setColour (juce::TextEditor::highlightColourId, c.accent.withAlpha (0.35f));
    setColour (juce::TextEditor::highlightedTextColourId, c.text);
    setColour (juce::CaretComponent::caretColourId, c.accent);

    setColour (juce::ComboBox::backgroundColourId, c.field);
    setColour (juce::ComboBox::outlineColourId, c.fieldBorder);
    setColour (juce::ComboBox::textColourId, c.text);
    setColour (juce::ComboBox::arrowColourId, c.textSecondary);
    setColour (juce::ComboBox::focusedOutlineColourId, c.accent);

    setColour (juce::PopupMenu::backgroundColourId, c.menu);
    setColour (juce::PopupMenu::textColourId, c.menuText);
    setColour (juce::PopupMenu::headerTextColourId, c.menuHeader);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, c.menuHighlight);
    setColour (juce::PopupMenu::highlightedTextColourId, c.menuText);

    setColour (juce::ScrollBar::thumbColourId, c.scrollbar);
    setColour (juce::ScrollBar::trackColourId, juce::Colours::transparentBlack);

    setColour (juce::TreeView::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::TreeView::linesColourId, c.panelBorder);
    setColour (juce::TreeView::selectedItemBackgroundColourId, juce::Colours::transparentBlack);

    setColour (juce::TooltipWindow::backgroundColourId, c.tooltip);
    setColour (juce::TooltipWindow::textColourId, c.text);
    setColour (juce::TooltipWindow::outlineColourId, c.menuBorder);
}

juce::Typeface::Ptr GalliumLookAndFeel::getTypefaceForFont (const juce::Font& font)
{
    // Only the default sans-serif face is replaced; a font that asks for a
    // specific family (the text view's monospaced one) keeps it.
    if (font.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
    {
        if (regular != nullptr)
            return font.isBold() ? bold : (font.isItalic() ? italic : regular);

        if (family.isNotEmpty())
        {
            auto named = font;
            named.setTypefaceName (family);
            return LookAndFeel_V4::getTypefaceForFont (named);
        }
    }

    return LookAndFeel_V4::getTypefaceForFont (font);
}

// -- Knobs and sliders -------------------------------------------------------------

void GalliumLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider& slider)
{
    drawSliderCaption (g, slider);

    // The same circle LookAndFeel_V4 uses (bounds reduced by 10, radius from
    // the shorter side), so a knob is exactly the size it always was --
    // unless the slider asks for less room around it ("knobPadding").
    const auto& s = S();
    const float padding = (float) (int) slider.getProperties().getWithDefault ("knobPadding", 10);
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (padding);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    if (radius <= 1.0f)
        return;

    const auto centre = bounds.getCentre();
    const float alpha = slider.isEnabled() ? 1.0f : 0.5f;
    const auto valueColour = slider.findColour (juce::Slider::rotarySliderFillColourId).withMultipliedAlpha (alpha);
    const auto trackColour = slider.findColour (juce::Slider::rotarySliderOutlineColourId).withMultipliedAlpha (alpha);
    const float toAngle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
    const float origin = fillOrigin (slider);
    const float fromAngle = rotaryStartAngle + origin * (rotaryEndAngle - rotaryStartAngle);
    const bool centred = origin > 0.0f && origin < 1.0f;
    const auto direction = juce::Point<float> (std::sin (toAngle), -std::cos (toAngle));

    auto arc = [&] (float r, float from, float to)
    {
        juce::Path p;
        p.addCentredArc (centre.x, centre.y, r, r, 0.0f, juce::jmin (from, to), juce::jmax (from, to), true);
        return p;
    };

    // A knob that fills from its middle marks zero with a small notch across the ring.
    auto drawZeroNotch = [&] (float r, float w)
    {
        if (! centred)
            return;
        const auto dir = juce::Point<float> (std::sin (fromAngle), -std::cos (fromAngle));
        g.setColour (valueColour.withMultipliedAlpha (0.6f));
        g.drawLine ({ centre + dir * (r - w * 0.5f - 1.0f), centre + dir * (r + w * 0.5f + 1.0f) }, 1.5f);
    };

    const auto knobStyle = s.style.knob;
    const auto capColourFor = [&] { return s.colours.knob.withMultipliedAlpha (alpha); };
    const auto pointerFor = [&] (float a) { return s.colours.knobPointer.withMultipliedAlpha (alpha * a); };
    const bool hasValue = slider.isEnabled() && std::abs (sliderPos - origin) > 0.0005f;
    const float lo = juce::jmin (fromAngle, toAngle), hi = juce::jmax (fromAngle, toAngle);
    auto lit = [&] (float angle) { return slider.isEnabled() && angle >= lo - 0.001f && angle <= hi + 0.001f; };
    auto pointAt = [&] (float angle, float r) { return centre + juce::Point<float> (std::sin (angle), -std::cos (angle)) * r; };

    if (knobStyle == skin::KnobStyle::dial)
    {
        // A vintage dial: tick marks around a shaded cap with a pointer line;
        // the ticks the value covers light up.
        const int ticks = radius > 14.0f ? 11 : 7;
        const float outer = radius, inner = radius * 0.8f;
        for (int i = 0; i < ticks; ++i)
        {
            const float a = rotaryStartAngle + (float) i / (float) (ticks - 1) * (rotaryEndAngle - rotaryStartAngle);
            const bool major = i == 0 || i == ticks - 1 || i == ticks / 2;
            g.setColour (lit (a) ? valueColour : trackColour);
            g.drawLine ({ pointAt (a, major ? inner - 1.0f : inner), pointAt (a, outer) }, major ? 1.6f : 1.1f);
        }

        const float capR = radius * 0.68f;
        const auto cap = juce::Rectangle<float> (capR * 2.0f, capR * 2.0f).withCentre (centre);
        if (s.shape.shadow > 0.0f)
        {
            g.setColour (s.colours.shadow.withMultipliedAlpha (0.6f * s.shape.shadow * alpha));
            g.fillEllipse (cap.translated (0.0f, 1.5f).expanded (0.5f));
        }
        juce::Path disc;
        disc.addEllipse (cap);
        skin::fillShaded (g, disc, cap, capColourFor(), juce::jmax (0.08f, s.shape.lighting * 2.0f));
        g.setColour (trackColour);
        g.drawEllipse (cap.reduced (0.5f), 1.0f);
        g.setColour (pointerFor (1.0f));
        g.drawLine ({ pointAt (toAngle, capR * 0.15f), pointAt (toAngle, capR * 0.92f) }, juce::jmax (1.6f, radius * 0.1f));
        return;
    }

    if (knobStyle == skin::KnobStyle::dots)
    {
        // A ring of LED dots, lit between zero (or the start) and the value,
        // around a small cap.
        const int count = juce::jlimit (9, 21, juce::roundToInt (radius * 0.95f));
        const float ringR = radius - 2.0f;
        const float dotD = juce::jlimit (1.8f, 4.0f, radius * 0.16f);
        for (int i = 0; i < count; ++i)
        {
            const float a = rotaryStartAngle + (float) i / (float) (count - 1) * (rotaryEndAngle - rotaryStartAngle);
            const auto p = pointAt (a, ringR);
            if (lit (a) && hasValue)
            {
                g.setColour (valueColour.withMultipliedAlpha (0.3f * juce::jmax (0.3f, s.shape.knobGlow * 2.0f)));
                g.fillEllipse (juce::Rectangle<float> (dotD * 2.2f, dotD * 2.2f).withCentre (p));
                g.setColour (valueColour);
            }
            else
            {
                g.setColour (trackColour);
            }
            g.fillEllipse (juce::Rectangle<float> (dotD, dotD).withCentre (p));
        }

        const float capR = radius * 0.55f;
        const auto cap = juce::Rectangle<float> (capR * 2.0f, capR * 2.0f).withCentre (centre);
        juce::Path disc;
        disc.addEllipse (cap);
        skin::fillShaded (g, disc, cap, capColourFor(), s.shape.lighting * 1.6f);
        g.setColour (pointerFor (1.0f));
        g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre (pointAt (toAngle, capR * 0.62f)));
        return;
    }

    if (knobStyle == skin::KnobStyle::needle)
    {
        // A gauge: a thin scale arc with end ticks, the value along it, and
        // a needle from a small hub.
        const float arcR = radius - 1.5f;
        g.setColour (trackColour);
        g.strokePath (arc (arcR, rotaryStartAngle, rotaryEndAngle), roundStroke (1.5f));
        for (const float a : { rotaryStartAngle, (rotaryStartAngle + rotaryEndAngle) * 0.5f, rotaryEndAngle })
            g.drawLine ({ pointAt (a, arcR - 3.5f), pointAt (a, arcR + 1.0f) }, 1.2f);
        if (hasValue)
        {
            g.setColour (valueColour);
            g.strokePath (arc (arcR, fromAngle, toAngle), roundStroke (2.5f));
        }
        drawZeroNotch (arcR, 2.5f);

        g.setColour (pointerFor (1.0f));
        g.drawLine ({ pointAt (toAngle + juce::MathConstants<float>::pi, radius * 0.12f), pointAt (toAngle, arcR - 2.0f) },
                    juce::jmax (1.3f, radius * 0.07f));
        const float hub = juce::jmax (3.0f, radius * 0.22f);
        g.setColour (capColourFor());
        g.fillEllipse (juce::Rectangle<float> (hub * 2.0f, hub * 2.0f).withCentre (centre));
        g.setColour (pointerFor (0.9f));
        g.drawEllipse (juce::Rectangle<float> (hub * 2.0f, hub * 2.0f).withCentre (centre).reduced (0.5f), 1.0f);
        return;
    }

    if (knobStyle == skin::KnobStyle::pie)
    {
        // A filled wedge from zero (or the start) to the value, on a disc,
        // with a pointer to the rim.
        const float r = radius - 1.0f;
        const auto disc = juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (centre);
        g.setColour (trackColour);
        g.fillEllipse (disc);

        if (hasValue)
        {
            juce::Path wedge;
            wedge.addPieSegment (disc, lo, hi, 0.0f);
            g.setColour (valueColour.withMultipliedAlpha (0.85f));
            g.fillPath (wedge);
        }

        g.setColour (capColourFor());
        g.drawEllipse (disc.reduced (0.5f), 1.0f);
        const float hub = r * 0.32f;
        g.fillEllipse (juce::Rectangle<float> (hub * 2.0f, hub * 2.0f).withCentre (centre));
        g.setColour (pointerFor (1.0f));
        g.drawLine ({ pointAt (toAngle, hub * 0.4f), pointAt (toAngle, r) }, juce::jmax (1.5f, radius * 0.09f));
        drawZeroNotch (r, 2.0f);
        return;
    }

    if (knobStyle == skin::KnobStyle::arc)
    {
        // LookAndFeel_V4's own proportions: a thick arc and a dot on its end.
        const float lineW = juce::jmin (8.0f, radius * 0.5f);
        const float arcR = radius - lineW * 0.5f;

        g.setColour (trackColour);
        g.strokePath (arc (arcR, rotaryStartAngle, rotaryEndAngle), roundStroke (lineW));

        if (slider.isEnabled())
        {
            g.setColour (valueColour);
            g.strokePath (arc (arcR, fromAngle, toAngle), roundStroke (lineW));
        }
        drawZeroNotch (arcR, lineW);

        const float thumbW = lineW * 2.0f;
        const auto thumb = centre + direction * arcR;
        g.setColour (s.colours.knobPointer.withMultipliedAlpha (alpha));
        g.fillEllipse (juce::Rectangle<float> (thumbW, thumbW).withCentre (thumb));
        return;
    }

    const float trackW = juce::jmax (2.0f, radius * s.shape.knobTrack);
    const float arcR = radius - trackW * 0.5f;

    g.setColour (trackColour);
    g.strokePath (arc (arcR, rotaryStartAngle, rotaryEndAngle), roundStroke (trackW));

    drawZeroNotch (arcR, trackW);

    if (std::abs (sliderPos - origin) > 0.0005f)
    {
        const auto valueArc = arc (arcR, fromAngle, toAngle);
        if (s.shape.knobGlow > 0.0f)
        {
            g.setColour (valueColour.withMultipliedAlpha (s.shape.knobGlow));
            g.strokePath (valueArc, roundStroke (trackW * 2.6f));
        }
        g.setColour (valueColour);
        g.strokePath (valueArc, roundStroke (trackW));
    }

    // The cap inside the ring.
    const float capR = radius - trackW - juce::jmax (1.5f, radius * 0.12f);
    if (capR <= 1.5f)
        return;

    const auto cap = juce::Rectangle<float> (capR * 2.0f, capR * 2.0f).withCentre (centre);
    const auto capColour = s.colours.knob.withMultipliedAlpha (alpha);
    const auto pointerColour = s.colours.knobPointer.withMultipliedAlpha (alpha * 0.95f);

    if (s.style.knob == skin::KnobStyle::wheel)
    {
        if (s.shape.shadow > 0.0f)
        {
            g.setColour (s.colours.shadow.withMultipliedAlpha (0.7f * s.shape.shadow * alpha));
            g.fillEllipse (cap.translated (0.0f, 1.0f).expanded (0.5f));
        }

        juce::Path disc;
        disc.addEllipse (cap);
        skin::fillShaded (g, disc, cap, capColour, s.shape.lighting * 1.6f);

        if (s.shape.lighting > 0.0f)
        {
            g.setColour (juce::Colours::white.withAlpha (juce::jmin (0.15f, s.shape.lighting * 1.5f) * alpha));
            g.drawEllipse (cap.reduced (0.5f), 1.0f);
        }

        g.setColour (pointerColour);
        g.drawLine ({ centre + direction * (capR * 0.25f), centre + direction * (capR * 0.82f) }, juce::jmax (1.5f, radius * 0.11f));
    }
    else // flat: a plain disc, pointer to the rim
    {
        g.setColour (capColour);
        g.fillEllipse (cap);
        g.setColour (pointerColour);
        g.drawLine ({ centre + direction * (capR * 0.4f), centre + direction * capR }, juce::jmax (1.5f, radius * 0.12f));
    }
}

void GalliumLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                           float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle style,
                                           juce::Slider& slider)
{
    drawSliderCaption (g, slider);

    if (slider.isBar() || slider.isTwoValue() || slider.isThreeValue())
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
        return;
    }

    const auto& s = S();
    const bool horizontal = slider.isHorizontal();
    const float alpha = slider.isEnabled() ? 1.0f : 0.5f;

    // LookAndFeel_V4's end points, so the thumb sits where it always has.
    const juce::Point<float> start (horizontal ? (float) x : (float) x + (float) width * 0.5f,
                                    horizontal ? (float) y + (float) height * 0.5f : (float) (height + y));
    const juce::Point<float> end (horizontal ? (float) (width + x) : start.x, horizontal ? start.y : (float) y);
    const juce::Point<float> thumb (horizontal ? sliderPos : start.x, horizontal ? start.y : sliderPos);

    const auto trackColour = slider.findColour (juce::Slider::backgroundColourId).withMultipliedAlpha (alpha);
    const auto fillColour = slider.findColour (juce::Slider::trackColourId).withMultipliedAlpha (alpha);
    const auto thumbColour = slider.findColour (juce::Slider::thumbColourId).withMultipliedAlpha (alpha);

    juce::Path track;
    track.startNewSubPath (start);
    track.lineTo (end);
    g.setColour (trackColour);
    g.strokePath (track, roundStroke (s.shape.sliderTrack));

    // The fill runs from the start, or, for a slider that goes from negative
    // to positive, out from zero (marked with a small tick).
    const float origin = fillOrigin (slider);
    const auto from = start + (end - start) * origin;
    if (origin > 0.0f && origin < 1.0f)
    {
        const auto across = horizontal ? juce::Point<float> (0.0f, 1.0f) : juce::Point<float> (1.0f, 0.0f);
        const float reach = s.shape.sliderTrack * 0.5f + 3.0f;
        g.setColour (fillColour.withMultipliedAlpha (0.6f));
        g.drawLine ({ from - across * reach, from + across * reach }, 1.5f);
    }

    if (from.getDistanceFrom (thumb) > 0.25f)
    {
        juce::Path value;
        value.startNewSubPath (from);
        value.lineTo (thumb);
        g.setColour (fillColour);
        g.strokePath (value, roundStroke (s.shape.sliderTrack));
    }

    // Same diameter as LookAndFeel_V4's thumb.
    const float d = (float) getSliderThumbRadius (slider) + 1.0f;
    const auto shadowColour = s.colours.shadow.withMultipliedAlpha (s.shape.shadow * alpha);

    switch (s.style.sliderThumb)
    {
        case skin::ThumbStyle::bar:
        {
            const auto bar = horizontal ? juce::Rectangle<float> (d * 0.5f, d * 1.25f).withCentre (thumb)
                                        : juce::Rectangle<float> (d * 1.25f, d * 0.5f).withCentre (thumb);
            g.setColour (shadowColour);
            g.fillRoundedRectangle (bar.translated (0.0f, 1.0f).expanded (0.5f), 2.5f);
            g.setColour (thumbColour);
            g.fillRoundedRectangle (bar, 2.0f);
            break;
        }

        case skin::ThumbStyle::flat:
        {
            const auto dot = juce::Rectangle<float> (d, d).withCentre (thumb);
            g.setColour (thumbColour);
            g.fillEllipse (dot);
            break;
        }

        case skin::ThumbStyle::ring:
        {
            const auto ring = juce::Rectangle<float> (d * 0.9f, d * 0.9f).withCentre (thumb);
            g.setColour (s.colours.nodeBody.withMultipliedAlpha (alpha));
            g.fillEllipse (ring);
            g.setColour (thumbColour);
            g.drawEllipse (ring.reduced (1.25f), 2.5f);
            break;
        }

        case skin::ThumbStyle::diamond:
        {
            const float h = d * 0.62f;
            juce::Path p;
            p.startNewSubPath (thumb.x, thumb.y - h);
            p.lineTo (thumb.x + h, thumb.y);
            p.lineTo (thumb.x, thumb.y + h);
            p.lineTo (thumb.x - h, thumb.y);
            p.closeSubPath();
            g.setColour (shadowColour);
            g.fillPath (p, juce::AffineTransform::translation (0.0f, 1.0f));
            g.setColour (thumbColour);
            g.fillPath (p);
            g.setColour (fillColour);
            g.strokePath (p, juce::PathStrokeType (1.2f));
            break;
        }

        case skin::ThumbStyle::fader:
        {
            // A mixing-desk fader cap: long across the track, with grip lines
            // and a centre line in the value colour.
            const auto cap = horizontal ? juce::Rectangle<float> (d * 0.75f, d * 1.45f).withCentre (thumb)
                                        : juce::Rectangle<float> (d * 1.45f, d * 0.75f).withCentre (thumb);
            g.setColour (shadowColour);
            g.fillRoundedRectangle (cap.translated (0.0f, 1.5f).expanded (0.5f), 2.0f);
            juce::Path body;
            body.addRoundedRectangle (cap, 1.5f);
            skin::fillShaded (g, body, cap, thumbColour, juce::jmax (0.15f, s.shape.lighting * 3.0f));
            g.setColour (s.colours.shadow.withMultipliedAlpha (0.35f * alpha));
            for (const float t : { -0.3f, 0.3f })
            {
                if (horizontal)
                    g.fillRect (juce::Rectangle<float> (cap.getWidth() - 4.0f, 1.0f).withCentre (cap.getCentre().translated (0.0f, cap.getHeight() * t)));
                else
                    g.fillRect (juce::Rectangle<float> (1.0f, cap.getHeight() - 4.0f).withCentre (cap.getCentre().translated (cap.getWidth() * t, 0.0f)));
            }
            g.setColour (fillColour);
            g.fillRect (horizontal ? juce::Rectangle<float> (cap.getWidth() - 2.0f, 1.5f).withCentre (cap.getCentre())
                                   : juce::Rectangle<float> (1.5f, cap.getHeight() - 2.0f).withCentre (cap.getCentre()));
            break;
        }

        case skin::ThumbStyle::line:
        {
            const auto tick = horizontal ? juce::Rectangle<float> (2.5f, d * 1.2f).withCentre (thumb)
                                         : juce::Rectangle<float> (d * 1.2f, 2.5f).withCentre (thumb);
            g.setColour (thumbColour);
            g.fillRoundedRectangle (tick, 1.0f);
            break;
        }

        case skin::ThumbStyle::raised:
        default:
        {
            const auto cap = juce::Rectangle<float> (d, d).withCentre (thumb);
            g.setColour (shadowColour);
            g.fillEllipse (cap.translated (0.0f, 1.0f).expanded (1.0f));
            juce::Path disc;
            disc.addEllipse (cap);
            skin::fillShaded (g, disc, cap, thumbColour, juce::jmax (0.1f, s.shape.lighting * 3.0f));
            g.setColour (fillColour);
            g.fillEllipse (cap.reduced (d * 0.33f));
            break;
        }
    }
}

namespace
{
    /** The number beside a slider. JUCE's own ignores the scroll wheel, so
        scrolling stopped dead wherever the pointer met one. This passes it on
        to what's behind the slider: over the number, it never turns it. */
    class ValueBox : public juce::Label
    {
    public:
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
        {
            auto* slider = getParentComponent();
            if (auto* behind = slider != nullptr ? slider->getParentComponent() : nullptr)
                behind->mouseWheelMove (e.getEventRelativeTo (behind), wheel);
        }

        // Beside a knob: a click types, and a drag turns the knob, which is a
        // smaller thing to hit. A right-click, or a macro's Link, is the knob's too.
        void mouseDown (const juce::MouseEvent& e) override
        {
            pressed = ! e.mods.isPopupMenu();
            turning = stretching = false;
            const auto* taker = dynamic_cast<const macrolinks::Taker*> (getParentComponent());
            if (getKnob() == nullptr)
                juce::Label::mouseDown (e);
            else if (taker != nullptr && (e.mods.isPopupMenu() || taker->isBeingLinked()))
                turn (e);
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            auto* knob = getKnob();
            if (knob == nullptr)
                juce::Label::mouseDrag (e);
            else if (stretching)
                dynamic_cast<MacroLinkableSlider*> (knob)->dragNumber (std::exchange (lastY, e.position.y) - e.position.y, e.mods.isShiftDown());
            else if (turning)
                knob->mouseDrag (e.getEventRelativeTo (knob));
            else if (pressed && ! isBeingEdited() && knob->isEnabled()
                     && e.source.getScreenPosition().getDistanceFrom (e.source.getLastMouseDownPosition()) >= 4.0f) // until then it's still a click, however slow
            {
                if (auto* setting = dynamic_cast<MacroLinkableSlider*> (knob); setting != nullptr && setting->isGrowing())
                {
                    setting->startNumberDrag();
                    stretching = true;
                    lastY = e.position.y;
                }
                else
                    turn (e);
            }
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            const bool wasPressed = std::exchange (pressed, false);
            auto* knob = getKnob();
            if (knob == nullptr)
                juce::Label::mouseUp (e);
            else if (std::exchange (turning, false))
                knob->mouseUp (e.getEventRelativeTo (knob));
            else if (std::exchange (stretching, false))
                return;
            else if (wasPressed && contains (e.getPosition()))
            {
                // Under a macro there's no number to type, but a range to set.
                auto* taker = dynamic_cast<macrolinks::Taker*> (knob);
                if ((taker == nullptr || ! taker->showRange()) && isEditable() && isEnabled())
                    showEditor();
            }
        }

        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            return createIgnoredAccessibilityHandler (*this); // the slider speaks for it
        }

    private:
        juce::Slider* getKnob() const
        {
            auto* slider = dynamic_cast<juce::Slider*> (getParentComponent());
            return slider != nullptr && slider->isRotary() ? slider : nullptr;
        }

        void turn (const juce::MouseEvent& e)
        {
            turning = true;
            getKnob()->mouseDown (e.getEventRelativeTo (getKnob()));
        }

        void editorShown (juce::TextEditor* editor) override
        {
            editor->setBounds (getLocalBounds().withTrimmedRight (roomInBox (*this)));
            editor->setJustification (juce::Justification::centred);
        }

        bool pressed = false, turning = false;
        bool stretching = false; // MacroLinkableSlider::dragNumber()
        float lastY = 0.0f;
    };
}

juce::Label* GalliumLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    const std::unique_ptr<juce::Label> plain (LookAndFeel_V4::createSliderTextBox (slider));
    auto* box = new ValueBox();
    plain->copyAllExplicitColoursTo (*box);
    box->setJustificationType (plain->getJustificationType());
    box->setKeyboardType (juce::TextInputTarget::decimalKeyboard);
    // Squeeze a long value a little before it's cut short with "...".
    box->setMinimumHorizontalScale (0.8f);
    return box;
}

juce::Slider::SliderLayout GalliumLookAndFeel::getSliderLayout (juce::Slider& slider)
{
    auto layout = LookAndFeel_V4::getSliderLayout (slider);
    if (captionOf (slider).isEmpty())
        return layout;

    // The caption gets a strip across the top; the value box and the
    // knob or track share what's left, laid out as they would be without it.
    constexpr int top = sliderCaptionHeight;
    const auto position = slider.getTextBoxPosition();

    if (position == juce::Slider::TextBoxLeft || position == juce::Slider::TextBoxRight)
    {
        layout.textBoxBounds.setY (top + (slider.getHeight() - top - layout.textBoxBounds.getHeight()) / 2);
        layout.sliderBounds.setTop (juce::jmax (layout.sliderBounds.getY(), top));
    }
    else
    {
        if (position == juce::Slider::TextBoxAbove)
            layout.textBoxBounds.translate (0, top);
        layout.sliderBounds.setTop (layout.sliderBounds.getY() + top);
    }

    return layout;
}

void GalliumLookAndFeel::drawSliderCaption (juce::Graphics& g, juce::Slider& slider)
{
    const auto caption = captionOf (slider);
    if (caption.isEmpty())
        return;

    const auto& s = S();
    const bool upper = s.style.captions == skin::CaptionStyle::upper;
    const auto position = slider.getTextBoxPosition();
    auto area = juce::Rectangle<int> (0, 0, slider.getWidth(), sliderCaptionHeight);
    auto justification = juce::Justification::centred;

    // Over the value box, lined up with its text, when the box is beside
    // the track; centred over the knob otherwise.
    if (position == juce::Slider::TextBoxLeft || position == juce::Slider::TextBoxRight)
    {
        const auto box = getSliderLayout (slider).textBoxBounds;
        area = area.withLeft (box.getX() + 3);
        justification = juce::Justification::centredLeft;
    }

    useCaptionFont (g, slider.isEnabled());
    // Capitals, except unit words whose case carries meaning ("dB", "Hz").
    auto text = caption;
    if (upper)
    {
        auto words = juce::StringArray::fromTokens (caption, " ", "");
        for (auto& w : words)
            if (! (w == "dB" || w == "Hz" || w == "kHz" || w == "ms"))
                w = w.toUpperCase();
        text = words.joinIntoString (" ");
    }

    g.drawFittedText (text, area, justification, 1, 0.75f); // squeezed a little rather than cut
}

// -- Text --------------------------------------------------------------------------------

juce::BorderSize<int> GalliumLookAndFeel::getLabelBorderSize (juce::Label& label)
{
    auto border = LookAndFeel_V4::getLabelBorderSize (label);
    if (const int room = roomInBox (label); room > 0)
        border = { border.getTop(), 3, border.getBottom(), room + 3 };
    return border;
}

juce::Font GalliumLookAndFeel::getLabelFont (juce::Label& label)
{
    // A knob or slider's value box: size the text to the box, with room
    // above and below, rather than a fixed size that fills short boxes to
    // the edges. Also used for the text editor that opens on a double-click.
    if (isValueBox (label))
        return juce::Font (juce::FontOptions (juce::jmin (S().shape.valueFontSize, (float) label.getHeight() * 0.7f)));

    return LookAndFeel_V4::getLabelFont (label);
}

void GalliumLookAndFeel::drawLabel (juce::Graphics& g, juce::Label& label)
{
    const auto& s = S();
    const auto bounds = label.getLocalBounds().toFloat();
    const auto background = label.findColour (juce::Label::backgroundColourId);
    const auto outline = label.findColour (juce::Label::outlineColourId);
    const bool boxed = isValueBox (label) || ! outline.isTransparent();
    const float corner = juce::jmin (s.shape.fieldCorner, bounds.getHeight() * 0.5f);

    if (! background.isTransparent())
    {
        g.setColour (background);
        if (boxed)
            g.fillRoundedRectangle (bounds.reduced (0.5f), corner);
        else
            g.fillAll();
    }

    if (! label.isBeingEdited())
    {
        auto text = label.findColour (juce::Label::textColourId);
        if (const auto role = label.getProperties().getWithDefault ("skinColour", juce::var()).toString(); role.isNotEmpty())
            text = s.colourNamed (role).value_or (text);

        auto font = getLabelFont (label);
        const auto area = getLabelBorderSize (label).subtractedFrom (label.getLocalBounds());

        // A value too long for its box gets smaller text rather than "...".
        if (isValueBox (label))
        {
            const float needed = juce::GlyphArrangement::getStringWidth (font, label.getText());
            if (needed > (float) area.getWidth() && needed > 0.0f)
                font = font.withHeight (juce::jmax (8.5f, font.getHeight() * (float) area.getWidth() / needed));
        }

        // Not a number but what sets it instead ("MIDI"), in that one's colour.
        const auto* owner = label.getParentComponent();
        const auto named = owner != nullptr ? s.colourNamed (owner->getProperties()["boxColour"].toString()) : std::nullopt;
        g.setColour (named.value_or (text.withMultipliedAlpha (label.isEnabled() ? 1.0f : 0.5f)));
        g.setFont (font);

        g.drawFittedText (label.getText(), area, label.getJustificationType(),
                          juce::jmax (1, (int) ((float) area.getHeight() / font.getHeight())),
                          label.getMinimumHorizontalScale());
    }

    if (boxed && ! outline.isTransparent())
    {
        g.setColour (label.isBeingEdited() ? s.colours.accent : outline);
        g.drawRoundedRectangle (bounds.reduced (0.5f), corner, 1.0f);
    }
}

void GalliumLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    const auto r = juce::Rectangle<float> ((float) width, (float) height).reduced (0.5f);
    g.setColour (editor.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (r, juce::jmin (S().shape.fieldCorner, r.getHeight() * 0.5f));
}

void GalliumLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    if (! editor.isEnabled())
        return;

    const auto r = juce::Rectangle<float> ((float) width, (float) height).reduced (0.5f);
    const float corner = juce::jmin (S().shape.fieldCorner, r.getHeight() * 0.5f);
    const bool focused = editor.hasKeyboardFocus (true) && ! editor.isReadOnly();

    g.setColour (editor.findColour (focused ? juce::TextEditor::focusedOutlineColourId : juce::TextEditor::outlineColourId));
    g.drawRoundedRectangle (r, corner, focused ? 1.5f : 1.0f);
}

// -- Buttons -------------------------------------------------------------------------

void GalliumLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                                               bool isMouseOverButton, bool isButtonDown)
{
    const auto& s = S();
    const auto role = roleOf (button);
    const float bw = s.shape.buttonBorder;
    const auto bounds = button.getLocalBounds().toFloat().reduced (juce::jmax (0.5f, bw * 0.5f));
    const auto buttonStyle = s.style.buttons;
    const float corner = buttonStyle == skin::ButtonStyle::pill  ? bounds.getHeight() * 0.5f
                       : buttonStyle == skin::ButtonStyle::bevel ? juce::jmin (s.shape.controlCorner, 2.0f, bounds.getHeight() * 0.5f)
                                                                 : juce::jmin (s.shape.controlCorner, bounds.getHeight() * 0.5f);
    const auto shape = roundedRect (bounds, corner, ! button.isConnectedOnLeft(), ! button.isConnectedOnRight());

    if (role == "delete" && s.style.deleteButton == skin::DeleteStyle::plain && ! isMouseOverButton && ! isButtonDown)
        return;

    // Breadcrumb parts: just text (drawButtonText); a faint pill on hover.
    if (role == "crumb" || role == "crumbCurrent")
    {
        if (role == "crumb" && (isMouseOverButton || isButtonDown))
        {
            const auto r = button.getLocalBounds().toFloat().reduced (1.0f, 3.0f);
            g.setColour (s.colours.toggleText.withMultipliedAlpha (isButtonDown ? 0.16f : 0.09f));
            g.fillRoundedRectangle (r, juce::jmin (s.shape.controlCorner, r.getHeight() * 0.5f));
        }
        return;
    }

    // A toolbar button: no fill or outline of its own (it has an icon and
    // text, drawn in drawButtonText); a soft fill on hover, an accent tint while on.
    if (role == "toolbar")
    {
        const auto box = button.getLocalBounds().toFloat().reduced (0.0f, 1.0f);
        const float c = juce::jmin (s.shape.controlCorner, box.getHeight() * 0.5f);
        if (button.getToggleState())
        {
            g.setColour (s.colours.accent.withMultipliedAlpha (0.16f));
            g.fillRoundedRectangle (box, c);
        }
        if (isMouseOverButton || isButtonDown)
        {
            g.setColour (s.colours.toggleText.withMultipliedAlpha (isButtonDown ? 0.18f : 0.1f));
            g.fillRoundedRectangle (box, c);
        }
        return;
    }

    if (role == "addTile")
    {
        const auto tile = button.getLocalBounds().toFloat().reduced (1.0f);
        const float c = juce::jmin (s.shape.controlCorner, tile.getWidth() * 0.5f);
        if (isMouseOverButton || isButtonDown)
        {
            g.setColour (s.colours.toggleText.withMultipliedAlpha (isButtonDown ? 0.16f : 0.08f));
            g.fillRoundedRectangle (tile, c);
        }

        juce::Path outline, dashed;
        outline.addRoundedRectangle (tile, c);
        const float dashes[] = { 4.0f, 3.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
        g.setColour (s.colours.buttonBorder.withMultipliedAlpha (button.isEnabled() ? (isMouseOverButton ? 1.0f : 0.7f) : 0.3f));
        g.fillPath (dashed);
        return;
    }

    auto base = backgroundColour;
    if (role == "primary")      base = s.colours.buttonPrimary;
    else if (role == "open")    base = s.colours.subgraphButton;
    else if (role == "current") base = s.colours.highlight;
    else if (role == "delete")  base = (isMouseOverButton || isButtonDown) ? s.colours.danger : s.colours.button;

    if (! button.isEnabled())
        base = base.withMultipliedAlpha (0.5f);
    else if (isButtonDown)
        base = base.darker (0.15f);
    else if (isMouseOverButton && role != "delete")
        base = base.brighter (0.1f);

    const bool emphasised = button.getToggleState() || role == "primary" || role == "current" || role == "open"
                         || (role == "delete" && (isMouseOverButton || isButtonDown));

    if (role != "swatch")
    {
        switch (buttonStyle)
        {
            case skin::ButtonStyle::flat:
                g.setColour (base);
                g.fillPath (shape);
                return;

            case skin::ButtonStyle::outline:
            {
                // Just an outline, filled only when on, emphasised, or under the mouse.
                if (emphasised)
                    g.setColour (base.withMultipliedAlpha (0.85f));
                else
                    g.setColour (s.colours.buttonText.withAlpha (isButtonDown ? 0.16f : (isMouseOverButton ? 0.08f : 0.0f)));
                g.fillPath (shape);
                g.setColour ((emphasised ? base.brighter (0.4f) : s.colours.buttonBorder.brighter (isMouseOverButton ? 0.25f : 0.0f))
                                 .withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.5f));
                g.strokePath (shape, juce::PathStrokeType (juce::jmax (1.0f, bw)));
                return;
            }

            case skin::ButtonStyle::bevel:
            {
                // Hardware: a flat face with a light top-left edge and a dark
                // bottom-right one, swapped while pressed.
                g.setColour (base);
                g.fillPath (shape);
                const auto light = juce::Colours::white.withAlpha (0.28f * (button.isEnabled() ? 1.0f : 0.5f));
                const auto dark = juce::Colours::black.withAlpha (0.45f * (button.isEnabled() ? 1.0f : 0.5f));
                const auto r = bounds.reduced (0.5f);
                g.setColour (isButtonDown ? dark : light);
                g.fillRect (r.withHeight (1.0f));
                g.fillRect (r.withWidth (1.0f));
                g.setColour (isButtonDown ? light : dark);
                g.fillRect (r.withTop (r.getBottom() - 1.0f));
                g.fillRect (r.withLeft (r.getRight() - 1.0f));
                if (bw > 0.0f)
                {
                    g.setColour (s.colours.shadow.withAlpha (0.6f));
                    g.strokePath (shape, juce::PathStrokeType (1.0f));
                }
                return;
            }

            case skin::ButtonStyle::glass:
            {
                // A glossy highlight across the top half, a soft rim.
                skin::fillShaded (g, shape, bounds, base, juce::jmax (0.12f, s.shape.lighting));
                g.saveState();
                g.reduceClipRegion (shape);
                const auto top = bounds.withHeight (bounds.getHeight() * 0.5f);
                g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (isButtonDown ? 0.08f : 0.24f), 0.0f, top.getY(),
                                                         juce::Colours::white.withAlpha (0.04f), 0.0f, top.getBottom(), false));
                g.fillRoundedRectangle (top.reduced (1.0f, 0.5f), corner);
                g.restoreState();
                g.setColour ((emphasised ? base.brighter (0.5f) : s.colours.buttonBorder).withMultipliedAlpha (button.isEnabled() ? 0.9f : 0.45f));
                g.strokePath (shape, juce::PathStrokeType (juce::jmax (1.0f, bw)));
                return;
            }

            case skin::ButtonStyle::raised:
            case skin::ButtonStyle::pill:
            default:
                break;
        }
    }

    skin::fillShaded (g, shape, bounds, base, role == "swatch" ? 0.0f : s.shape.lighting);

    if (bw > 0.0f)
    {
        auto border = s.colours.buttonBorder;
        if (role == "swatch")
            border = juce::Colours::white.withAlpha (isMouseOverButton ? 0.6f : 0.2f);
        else if (role == "delete" && (isMouseOverButton || isButtonDown))
            border = s.colours.danger.brighter (0.2f);
        else if (button.getToggleState() || role == "primary" || role == "current" || role == "open")
            border = base.brighter (0.35f);
        else if (isMouseOverButton)
            border = border.brighter (0.2f);

        g.setColour (border.withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.5f));
        g.strokePath (shape, juce::PathStrokeType (bw));
    }
}

void GalliumLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool isMouseOverButton, bool)
{
    const auto& s = S();
    const auto role = roleOf (button);
    auto colour = button.findColour (button.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);

    if (role == "primary")
        colour = s.colours.accentText;
    if (role == "open")
        colour = readableOn (s.colours.subgraphButton, s.colours.accentText);
    if (role == "current")
        colour = s.colours.text;
    if (role == "delete") // quiet until the mouse is on it: there's one on every node
        colour = isMouseOverButton ? s.colours.accentText : s.colours.textSecondary.withMultipliedAlpha (0.6f);
    colour = s.colourNamed (button.getProperties()["textColour"].toString()).value_or (colour);

    if (role == "toolbar" || role == "crumb" || role == "crumbCurrent" || role == "addTile")
    {
        const bool on = role == "toolbar" && button.getToggleState();
        // Lit: brighter than the accent on a dark skin, darker on a light one.
        const bool lightSkin = s.colours.window.getPerceivedBrightness() > 0.6f;
        const auto lit = lightSkin ? s.colours.accent.darker (0.7f) : s.colours.accent.brighter (0.25f);
        colour = on ? lit : (isMouseOverButton ? s.colours.text : s.colours.textSecondary);
        if (role == "crumb")
            colour = isMouseOverButton ? s.colours.text : s.colours.textDim;
        if (role == "crumbCurrent")
            colour = s.colours.text;
        if (role == "addTile")
            colour = isMouseOverButton ? s.colours.text : s.colours.textDim;
        colour = colour.withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.4f);

        const auto font = getTextButtonFont (button, button.getHeight());
        g.setFont (font);
        auto area = button.getLocalBounds().reduced (6, 0);

        // An optional icon before the text ("icon" property).
        // A button too narrow for both is only its icon.
        const auto icon = button.getProperties().getWithDefault ("icon", juce::var()).toString();
        if (icon.isNotEmpty())
        {
            const float iconSize = 12.0f;
            auto text = button.getButtonText();
            float textW = juce::GlyphArrangement::getStringWidth (font, text);
            if (iconSize + textW > (float) area.getWidth())
            {
                text.clear();
                textW = 0.0f;
            }
            const float gap = text.isEmpty() ? 0.0f : 6.0f;
            const float total = iconSize + gap + textW;
            const float x0 = (float) area.getCentreX() - total * 0.5f;
            const auto box = juce::Rectangle<float> (x0, (float) area.getCentreY() - iconSize * 0.5f, iconSize, iconSize);
            drawToolbarIcon (g, icon, box, on ? lit : colour.withMultipliedAlpha (0.85f));
            g.setColour (colour);
            g.drawText (text, juce::Rectangle<float> (x0 + iconSize + gap, (float) area.getY(), textW + 2.0f, (float) area.getHeight()),
                        juce::Justification::centredLeft, false);
            return;
        }

        g.setColour (colour);
        g.drawFittedText (button.getButtonText(), area, juce::Justification::centred, 1, 0.8f);
        return;
    }

    g.setColour (colour.withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.5f));

    // Only an icon ("icon" property), and nothing to read.
    if (const auto icon = button.getProperties().getWithDefault ("icon", juce::var()).toString(); icon.isNotEmpty() && button.getButtonText().isEmpty())
    {
        drawToolbarIcon (g, icon, button.getLocalBounds().toFloat().withSizeKeepingCentre (10.0f, 10.0f), colour.withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.5f));
        return;
    }

    // A delete button's "x" is drawn as a cross, centred.
    if (role == "delete" && button.getButtonText() == "x")
    {
        const auto c = button.getLocalBounds().toFloat().getCentre();
        const float r = juce::jmin ((float) button.getWidth(), (float) button.getHeight()) * 0.17f;
        juce::Path cross;
        cross.startNewSubPath (c.x - r, c.y - r);
        cross.lineTo (c.x + r, c.y + r);
        cross.startNewSubPath (c.x + r, c.y - r);
        cross.lineTo (c.x - r, c.y + r);
        g.strokePath (cross, roundStroke (1.4f));
        return;
    }

    // LookAndFeel_V2's text layout, unchanged.
    const auto font = getTextButtonFont (button, button.getHeight());
    g.setFont (font);

    const int yIndent = juce::jmin (4, button.proportionOfHeight (0.3f));
    const int cornerSize = juce::jmin (button.getHeight(), button.getWidth()) / 2;
    const int fontHeight = juce::roundToInt (font.getHeight() * 0.6f);
    const int leftIndent = juce::jmin (fontHeight, 2 + cornerSize / (button.isConnectedOnLeft() ? 4 : 2));
    const int rightIndent = juce::jmin (fontHeight, 2 + cornerSize / (button.isConnectedOnRight() ? 4 : 2));
    const int textWidth = button.getWidth() - leftIndent - rightIndent;

    if (textWidth > 0)
        g.drawFittedText (button.getButtonText(), leftIndent, yIndent, textWidth, button.getHeight() - yIndent * 2,
                          juce::Justification::centred, 2);
}

void GalliumLookAndFeel::drawToolbarIcon (juce::Graphics& g, const juce::String& icon, juce::Rectangle<float> r, juce::Colour colour)
{
    // Small line icons, drawn so they scale with the skin's colours.
    juce::Path p;
    const float x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();

    if (icon == "sidebar")
    {
        p.addRoundedRectangle (r.reduced (0.5f), 2.0f);
        p.startNewSubPath (x + w * 0.38f, y + 0.5f);
        p.lineTo (x + w * 0.38f, y + h - 0.5f);
    }
    else if (icon == "patches")
    {
        // A list: three rows, each a dot and a line.
        for (int i = 0; i < 3; ++i)
        {
            const float yy = y + h * (0.18f + 0.32f * (float) i);
            p.addEllipse (x + 0.5f, yy - 1.2f, 2.4f, 2.4f);
            p.startNewSubPath (x + w * 0.32f, yy);
            p.lineTo (x + w - 0.5f, yy);
        }
    }
    else if (icon == "new")
    {
        p.startNewSubPath (x + w * 0.5f, y + 1.0f);
        p.lineTo (x + w * 0.5f, y + h - 1.0f);
        p.startNewSubPath (x + 1.0f, y + h * 0.5f);
        p.lineTo (x + w - 1.0f, y + h * 0.5f);
    }
    else if (icon == "minus")
    {
        p.startNewSubPath (x + 1.0f, y + h * 0.5f);
        p.lineTo (x + w - 1.0f, y + h * 0.5f);
    }
    else if (icon == "close")
    {
        p.startNewSubPath (x + 1.5f, y + 1.5f);
        p.lineTo (x + w - 1.5f, y + h - 1.5f);
        p.startNewSubPath (x + w - 1.5f, y + 1.5f);
        p.lineTo (x + 1.5f, y + h - 1.5f);
    }
    else if (icon == "previous" || icon == "next")
    {
        // A chevron, like a drop-down's.
        const float back = icon == "previous" ? 0.32f : 0.68f, front = 1.0f - back;
        p.startNewSubPath (x + w * front, y + h * 0.14f);
        p.lineTo (x + w * back, y + h * 0.5f);
        p.lineTo (x + w * front, y + h * 0.86f);
    }
    else if (icon == "keep")
    {
        // A sound: bars, louder in the middle.
        const float tall[] = { 0.3f, 0.75f, 1.0f, 0.55f, 0.25f };
        for (int i = 0; i < 5; ++i)
        {
            const float xx = x + 0.6f + (w - 1.2f) * (float) i / 4.0f;
            p.startNewSubPath (xx, y + h * 0.5f * (1.0f - tall[i]) + 0.4f);
            p.lineTo (xx, y + h * 0.5f * (1.0f + tall[i]) - 0.4f);
        }
    }
    else if (icon == "open")
    {
        p.startNewSubPath (x + 0.5f, y + h * 0.2f);
        p.lineTo (x + w * 0.4f, y + h * 0.2f);
        p.lineTo (x + w * 0.52f, y + h * 0.34f);
        p.lineTo (x + w - 0.5f, y + h * 0.34f);
        p.lineTo (x + w - 0.5f, y + h * 0.88f);
        p.lineTo (x + 0.5f, y + h * 0.88f);
        p.closeSubPath();
    }
    else if (icon == "save")
    {
        p.startNewSubPath (x + w * 0.5f, y + 0.5f);
        p.lineTo (x + w * 0.5f, y + h * 0.62f);
        p.startNewSubPath (x + w * 0.24f, y + h * 0.38f);
        p.lineTo (x + w * 0.5f, y + h * 0.64f);
        p.lineTo (x + w * 0.76f, y + h * 0.38f);
        p.startNewSubPath (x + 0.5f, y + h * 0.7f);
        p.lineTo (x + 0.5f, y + h - 0.5f);
        p.lineTo (x + w - 0.5f, y + h - 0.5f);
        p.lineTo (x + w - 0.5f, y + h * 0.7f);
    }
    else if (icon == "undo" || icon == "redo")
    {
        // A hooked arrow pointing back (undo) or, mirrored, forward (redo).
        p.startNewSubPath (x + w * 0.36f, y + h * 0.12f);
        p.lineTo (x + w * 0.08f, y + h * 0.38f);
        p.lineTo (x + w * 0.36f, y + h * 0.64f);
        p.startNewSubPath (x + w * 0.08f, y + h * 0.38f);
        p.lineTo (x + w * 0.6f, y + h * 0.38f);
        p.cubicTo (x + w * 1.0f, y + h * 0.38f, x + w * 1.0f, y + h * 0.92f, x + w * 0.6f, y + h * 0.92f);
        p.lineTo (x + w * 0.3f, y + h * 0.92f);
        if (icon == "redo")
            p.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f, r.getCentreX(), 0.0f));
    }
    else if (icon == "dragOut")
    {
        // An arrow leaving a box.
        p.startNewSubPath (x + w * 0.4f, y + h * 0.18f);
        p.lineTo (x + 0.5f, y + h * 0.18f);
        p.lineTo (x + 0.5f, y + h - 0.5f);
        p.lineTo (x + w * 0.82f, y + h - 0.5f);
        p.lineTo (x + w * 0.82f, y + h * 0.6f);
        p.startNewSubPath (x + w * 0.42f, y + h * 0.58f);
        p.lineTo (x + w - 0.5f, y + 0.5f);
        p.startNewSubPath (x + w * 0.62f, y + 0.5f);
        p.lineTo (x + w - 0.5f, y + 0.5f);
        p.lineTo (x + w - 0.5f, y + h * 0.38f);
    }
    else if (icon == "gear")
    {
        const auto c = r.getCentre();
        const float outer = w * 0.5f, inner = w * 0.3f;
        for (int i = 0; i < 8; ++i)
        {
            const float a = juce::MathConstants<float>::twoPi * (float) i / 8.0f;
            p.startNewSubPath (c + juce::Point<float> (std::sin (a), -std::cos (a)) * (inner + 1.0f));
            p.lineTo (c + juce::Point<float> (std::sin (a), -std::cos (a)) * outer);
        }
        p.addEllipse (juce::Rectangle<float> (inner * 2.0f, inner * 2.0f).withCentre (c));
    }

    g.setColour (colour);
    g.strokePath (p, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font GalliumLookAndFeel::getTextButtonFont (juce::TextButton& button, int buttonHeight)
{
    const auto role = roleOf (button);
    if (role == "toolbar" || role == "crumbCurrent")
        return juce::Font (juce::FontOptions (12.5f, juce::Font::bold));
    if (role == "crumb")
        return juce::Font (juce::FontOptions (12.5f));
    if (role == "addTile")
        return juce::Font (juce::FontOptions (18.0f));

    return LookAndFeel_V4::getTextButtonFont (button, buttonHeight);
}

void GalliumLookAndFeel::drawTickBox (juce::Graphics& g, juce::Component&, float x, float y, float w, float h,
                                      bool ticked, bool isEnabled, bool isMouseOverButton, bool)
{
    const auto& s = S();
    const auto box = juce::Rectangle<float> (x, y, w, h).reduced (1.0f);
    const float alpha = isEnabled ? 1.0f : 0.45f;
    const float corner = juce::jmin (s.shape.fieldCorner, box.getHeight() * 0.35f);

    if (ticked)
    {
        juce::Path p;
        p.addRoundedRectangle (box, corner);
        skin::fillShaded (g, p, box, s.colours.accent.withMultipliedAlpha (alpha), s.shape.lighting * 1.5f);

        juce::Path tick;
        tick.startNewSubPath (box.getX() + box.getWidth() * 0.26f, box.getCentreY() + box.getHeight() * 0.02f);
        tick.lineTo (box.getX() + box.getWidth() * 0.44f, box.getY() + box.getHeight() * 0.70f);
        tick.lineTo (box.getX() + box.getWidth() * 0.76f, box.getY() + box.getHeight() * 0.32f);
        g.setColour (s.colours.accentText.withMultipliedAlpha (alpha));
        g.strokePath (tick, roundStroke (juce::jmax (1.6f, w * 0.12f)));
    }
    else
    {
        g.setColour (s.colours.field.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (box, corner);
        g.setColour ((isMouseOverButton ? s.colours.buttonBorder.brighter (0.2f) : s.colours.buttonBorder).withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (box.reduced (0.5f), corner, 1.0f);
    }
}

// -- Drop-downs and menus ------------------------------------------------------------

void GalliumLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto& s = S();
    const auto bounds = juce::Rectangle<float> ((float) width, (float) height).reduced (0.5f);
    const float corner = juce::jmin (s.shape.fieldCorner, bounds.getHeight() * 0.5f);
    const bool hover = box.isMouseOver (true);

    g.setColour (box.findColour (juce::ComboBox::backgroundColourId).brighter (hover ? 0.06f : 0.0f));
    g.fillRoundedRectangle (bounds, corner);
    g.setColour (box.hasKeyboardFocus (true) ? s.colours.accent
                                             : (hover ? s.colours.buttonBorder : box.findColour (juce::ComboBox::outlineColourId)));
    g.drawRoundedRectangle (bounds, corner, 1.0f);

    // LookAndFeel_V4's arrow area, with a chevron.
    const juce::Rectangle<int> arrowZone (width - 30, 0, 20, height);
    juce::Path chevron;
    chevron.startNewSubPath ((float) arrowZone.getX() + 5.0f, (float) arrowZone.getCentreY() - 2.0f);
    chevron.lineTo ((float) arrowZone.getCentreX(), (float) arrowZone.getCentreY() + 2.5f);
    chevron.lineTo ((float) arrowZone.getRight() - 5.0f, (float) arrowZone.getCentreY() - 2.0f);

    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.4f));
    g.strokePath (chevron, roundStroke (1.6f));
}

// Text in drop-downs and beside checkboxes is body text (bodyFontSize),
// whatever the control's height -- not, as LookAndFeel_V4 has it, bigger the
// taller the control, which made a node's drop-down the largest text on it.
juce::Font GalliumLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    if (const auto size = box.getProperties().getWithDefault ("fontSize", juce::var()); ! size.isVoid())
        return juce::Font (juce::FontOptions ((float) size));

    return juce::Font (juce::FontOptions (juce::jmin (bodyFontSize, (float) box.getHeight() * 0.62f)));
}

void GalliumLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                           bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    const auto fontSize = juce::jmin (bodyFontSize, (float) button.getHeight() * 0.62f);
    const auto tickWidth = fontSize * 1.15f;

    drawTickBox (g, button, 4.0f, ((float) button.getHeight() - tickWidth) * 0.5f, tickWidth, tickWidth,
                 button.getToggleState(), button.isEnabled(), shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);

    g.setColour (button.findColour (juce::ToggleButton::textColourId));
    g.setFont (juce::Font (juce::FontOptions (fontSize)));
    if (! button.isEnabled())
        g.setOpacity (0.5f);

    g.drawFittedText (button.getButtonText(),
                      button.getLocalBounds().withTrimmedLeft (juce::roundToInt (tickWidth) + 10).withTrimmedRight (2),
                      juce::Justification::centredLeft, 10);
}

void GalliumLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
    g.setColour (S().colours.menuBorder);
    g.drawRect (0, 0, width, height, 1);
}

void GalliumLookAndFeel::drawCallOutBoxBackground (juce::CallOutBox& box, juce::Graphics& g, const juce::Path& outline, juce::Image& cachedShadow)
{
    if (cachedShadow.isNull())
    {
        cachedShadow = { juce::Image::ARGB, box.getWidth(), box.getHeight(), true };
        juce::Graphics shadow (cachedShadow);
        juce::DropShadow (S().colours.shadow.withAlpha (juce::jmin (1.0f, S().shape.shadow * 1.4f)), 8, { 0, 2 }).drawForPath (shadow, outline);
    }
    g.setColour (juce::Colours::black);
    g.drawImageAt (cachedShadow, 0, 0);
    g.setColour (S().colours.menu.withAlpha (1.0f)); // a list to read, over a graph full of text
    g.fillPath (outline);
    g.setColour (S().colours.menuBorder);
    g.strokePath (outline, juce::PathStrokeType (1.5f));
}

void GalliumLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator,
                                            bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                                            const juce::String& text, const juce::String& shortcutKeyText,
                                            const juce::Drawable* icon, const juce::Colour* textColourToUse)
{
    // LookAndFeel_V4's layout, so menu items stay the same size.
    const auto& s = S();

    if (isSeparator)
    {
        auto r = area.reduced (8, 0);
        r.removeFromTop (juce::roundToInt (((float) r.getHeight() * 0.5f) - 0.5f));
        g.setColour (s.colours.menuBorder);
        g.fillRect (r.removeFromTop (1));
        return;
    }

    const auto textColour = textColourToUse == nullptr ? findColour (juce::PopupMenu::textColourId) : *textColourToUse;
    auto r = area.reduced (1);

    auto itemTextColour = textColour.withMultipliedAlpha (isActive ? 1.0f : 0.4f);
    if (isHighlighted && isActive)
    {
        const auto hl = r.toFloat().reduced (3.0f, 0.5f);
        g.setColour (findColour (juce::PopupMenu::highlightedBackgroundColourId));
        g.fillRoundedRectangle (hl, juce::jmin (s.shape.controlCorner, 4.0f));
        itemTextColour = findColour (juce::PopupMenu::highlightedTextColourId);
    }
    g.setColour (itemTextColour);

    r.reduce (juce::jmin (5, area.getWidth() / 20), 0);

    auto font = getPopupMenuFont();
    const auto maxFontHeight = (float) r.getHeight() / 1.3f;
    if (font.getHeight() > maxFontHeight)
        font.setHeight (maxFontHeight);
    g.setFont (font);

    const auto iconArea = r.removeFromLeft (juce::roundToInt (maxFontHeight)).toFloat();

    if (icon != nullptr)
    {
        icon->drawWithin (g, iconArea, juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize, 1.0f);
        r.removeFromLeft (juce::roundToInt (maxFontHeight * 0.5f));
    }
    else if (isTicked)
    {
        const auto t = iconArea.reduced (iconArea.getWidth() * 0.22f, iconArea.getHeight() * 0.3f);
        juce::Path tick;
        tick.startNewSubPath (t.getX(), t.getCentreY());
        tick.lineTo (t.getX() + t.getWidth() * 0.38f, t.getBottom());
        tick.lineTo (t.getRight(), t.getY());
        g.setColour (s.colours.accent);
        g.strokePath (tick, roundStroke (1.8f));
        g.setColour (itemTextColour);
    }

    if (hasSubMenu)
    {
        const auto arrowH = 0.6f * getPopupMenuFont().getAscent();
        const auto ax = (float) r.removeFromRight ((int) arrowH).getX();
        const auto halfH = (float) r.getCentreY();

        juce::Path path;
        path.startNewSubPath (ax, halfH - arrowH * 0.5f);
        path.lineTo (ax + arrowH * 0.6f, halfH);
        path.lineTo (ax, halfH + arrowH * 0.5f);
        g.strokePath (path, roundStroke (1.6f));
    }

    r.removeFromRight (3);
    g.drawFittedText (text, r, juce::Justification::centredLeft, 1);

    if (shortcutKeyText.isNotEmpty())
    {
        auto f2 = font;
        f2.setHeight (f2.getHeight() * 0.75f);
        f2.setHorizontalScale (0.95f);
        g.setFont (f2);
        g.setColour (s.colours.textDim);
        g.drawText (shortcutKeyText, r, juce::Justification::centredRight, true);
    }
}

void GalliumLookAndFeel::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& sectionName)
{
    // LookAndFeel_V2's area; a small spaced caption instead of large bold text.
    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)).withExtraKerningFactor (0.08f));
    g.setColour (findColour (juce::PopupMenu::headerTextColourId));
    g.drawFittedText (sectionName.toUpperCase(), area.getX() + 12, area.getY(), area.getWidth() - 16,
                      (int) ((float) area.getHeight() * 0.8f), juce::Justification::bottomLeft, 1);
}

// -- Everything else -----------------------------------------------------------------------

void GalliumLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar& scrollbar, int x, int y, int width, int height,
                                        bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                                        bool isMouseOver, bool isMouseDown)
{
    const auto thumbBounds = isScrollbarVertical ? juce::Rectangle<int> (x, thumbStartPosition, width, thumbSize)
                                                 : juce::Rectangle<int> (thumbStartPosition, y, thumbSize, height);
    const float side = juce::jmin (3.0f, (float) (isScrollbarVertical ? width : height) * 0.25f); // the macro bar's is thin
    const auto thumb = thumbBounds.toFloat().reduced (isScrollbarVertical ? side : 1.0f, isScrollbarVertical ? 1.0f : side);

    auto c = scrollbar.findColour (juce::ScrollBar::thumbColourId);
    if (isMouseDown)      c = S().colours.accent;
    else if (isMouseOver) c = c.brighter (0.25f);

    g.setColour (c);
    g.fillRoundedRectangle (thumb, juce::jmin (thumb.getWidth(), thumb.getHeight()) * 0.5f);
}

void GalliumLookAndFeel::drawTreeviewPlusMinusBox (juce::Graphics& g, const juce::Rectangle<float>& area, juce::Colour,
                                                   bool isOpen, bool isMouseOver)
{
    // A chevron: right when closed, down when open.
    const auto c = area.getCentre();
    const float r = juce::jmin (area.getWidth(), area.getHeight()) * 0.22f;

    juce::Path chevron;
    if (isOpen)
    {
        chevron.startNewSubPath (c.x - r, c.y - r * 0.5f);
        chevron.lineTo (c.x, c.y + r * 0.5f);
        chevron.lineTo (c.x + r, c.y - r * 0.5f);
    }
    else
    {
        chevron.startNewSubPath (c.x - r * 0.5f, c.y - r);
        chevron.lineTo (c.x + r * 0.5f, c.y);
        chevron.lineTo (c.x - r * 0.5f, c.y + r);
    }

    g.setColour (isMouseOver ? S().colours.text : S().colours.textDim);
    g.strokePath (chevron, roundStroke (1.5f));
}

void GalliumLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto bounds = juce::Rectangle<float> ((float) width, (float) height);
    const float corner = juce::jmin (S().shape.controlCorner, 5.0f);
    g.setColour (findColour (juce::TooltipWindow::backgroundColourId));
    g.fillRoundedRectangle (bounds, corner);
    g.setColour (findColour (juce::TooltipWindow::outlineColourId));
    g.drawRoundedRectangle (bounds.reduced (0.5f), corner, 1.0f);

    // LookAndFeel_V4's text layout.
    juce::AttributedString s;
    s.setJustification (juce::Justification::centred);
    s.append (text, juce::Font (juce::FontOptions (13.0f)), findColour (juce::TooltipWindow::textColourId));

    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths (s, 400.0f);
    layout.draw (g, bounds);
}

void GalliumLookAndFeel::drawCornerResizer (juce::Graphics& g, int w, int h, bool isMouseOver, bool isMouseDragging)
{
    g.setColour ((isMouseOver || isMouseDragging) ? S().colours.textSecondary : S().colours.textDim);
    const float step = juce::jmin ((float) w, (float) h) / 4.0f;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col <= row; ++col)
        {
            const float cx = (float) w - step * 0.7f - (float) col * step;
            const float cy = (float) h - step * 0.7f - (float) (row - col) * step;
            g.fillEllipse (cx - 1.1f, cy - 1.1f, 2.2f, 2.2f);
        }
}

} // namespace gallium::editor
