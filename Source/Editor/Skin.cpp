#include "Skin.h"

namespace gallium::skin
{

namespace
{
    //==============================================================================
    // Style choices: key, allowed values (in enum order), description, and
    // accessors. The first value listed is not necessarily the default --
    // the default is whatever Skin::Style starts with.
    struct Choice
    {
        const char* key;
        juce::StringArray options;
        const char* description;
        int (*get) (const Skin&);
        void (*set) (Skin&, int);
    };

    const std::vector<Choice>& choices()
    {
        static const std::vector<Choice> list {
            { "knob", { "wheel", "arc", "flat", "dial", "dots", "needle", "pie" },
              "wheel: a cap with a pointer inside a thin value ring. arc: a thick value arc with a dot. flat: a plain disc with a ring. "
              "dial: a vintage cap inside a ring of tick marks. dots: a ring of LED dots that light up. "
              "needle: a gauge, a thin arc with a needle from the centre. pie: a filled wedge",
              [] (const Skin& s) { return (int) s.style.knob; },
              [] (Skin& s, int v) { s.style.knob = (KnobStyle) v; } },
            { "sliderThumb", { "raised", "flat", "bar", "ring", "diamond", "fader", "line" },
              "raised: a shaded round cap. flat: a plain dot. bar: a narrow upright handle. ring: a hollow circle. "
              "diamond: a small diamond. fader: a mixing-desk fader cap with a centre line. line: a thin upright line",
              [] (const Skin& s) { return (int) s.style.sliderThumb; },
              [] (Skin& s, int v) { s.style.sliderThumb = (ThumbStyle) v; } },
            { "nodeTitle", { "line", "fill", "plain", "gradient", "stripe", "outline", "dot" },
              "line: a category-coloured line along the top of the node. fill: the title bar takes the category colour. plain: no category colour. "
              "gradient: the category colour fades across the title bar. stripe: a category-coloured bar at the left of the title. "
              "outline: the node's outline takes the category colour. dot: a category-coloured dot before the title",
              [] (const Skin& s) { return (int) s.style.nodeTitle; },
              [] (Skin& s, int v) { s.style.nodeTitle = (TitleStyle) v; } },
            { "ports", { "ring", "dot", "square", "diamond", "bar", "led" },
              "ring: an input set to a constant is drawn as a hollow ring, a driven one as a dot. dot: always a dot. "
              "square, diamond: like ring, in that shape. bar: a small upright bar. led: a glowing dot",
              [] (const Skin& s) { return (int) s.style.ports; },
              [] (Skin& s, int v) { s.style.ports = (PortStyle) v; } },
            { "grid", { "dots", "lines", "none", "crosses", "graph", "diagonal", "staggered" },
              "The canvas background pattern. dots: a dot at each grid point. lines: ruled lines. none: plain. crosses: small plus marks. graph: graph paper, fine lines between the main ones. "
              "diagonal: slanted lines. staggered: dots offset on every other row",
              [] (const Skin& s) { return (int) s.style.grid; },
              [] (Skin& s, int v) { s.style.grid = (GridStyle) v; } },
            { "deleteButton", { "boxed", "plain" },
              "boxed: delete buttons have a fill and outline. plain: just the cross, with a fill on hover",
              [] (const Skin& s) { return (int) s.style.deleteButton; },
              [] (Skin& s, int v) { s.style.deleteButton = (DeleteStyle) v; } },
            { "captions", { "upper", "normal" },
              "How the small names above knobs and sliders are written: upper: CAPITALS, slightly spaced. normal: as written (\"Freq\")",
              [] (const Skin& s) { return (int) s.style.captions; },
              [] (Skin& s, int v) { s.style.captions = (CaptionStyle) v; } },
            { "buttons", { "raised", "flat", "outline", "pill", "bevel", "glass" },
              "raised: a shaded fill with an outline. flat: a plain fill, no outline. outline: just an outline until hovered or on. "
              "pill: fully rounded ends. bevel: a hardware-style raised edge, pressed in when down. glass: a glossy highlight across the top",
              [] (const Skin& s) { return (int) s.style.buttons; },
              [] (Skin& s, int v) { s.style.buttons = (ButtonStyle) v; } },
            { "cables", { "curve", "straight", "stepped", "angled", "sag" },
              "How cables run: curve: smooth S-curves. straight: straight lines. stepped: right angles with rounded corners. "
              "angled: out, across at a slant, and in, like a circuit board. sag: hanging down like real patch cables",
              [] (const Skin& s) { return (int) s.style.cables; },
              [] (Skin& s, int v) { s.style.cables = (CableStyle) v; } },
            { "toggles", { "pill", "box", "underline", "outline", "inset" },
              "Segmented selectors (LP/HP/BP, Scope/Spectrum/Vector): pill: a rounded track with a filled segment. box: squarer corners. "
              "underline: a line under the selected segment. outline: the selected segment outlined. inset: a recessed track with a raised segment",
              [] (const Skin& s) { return (int) s.style.toggles; },
              [] (Skin& s, int v) { s.style.toggles = (ToggleStyle) v; } },
        };
        return list;
    }

    const juce::StringArray& topLevelKeys()
    {
        static const juce::StringArray keys { "format", "version", "name", "author", "description", "base",
                                              "font", "colours", "categories", "shape", "style" };
        return keys;
    }

    bool setColourByKey (Skin::Colours& c, const juce::String& key, juce::Colour value)
    {
       #define X(k, def, doc) if (key == #k) { c.k = value; return true; }
        GALLIUM_SKIN_COLOURS (X)
       #undef X
        return false;
    }

    bool setCategoryByKey (Skin::Categories& c, const juce::String& key, juce::Colour value)
    {
       #define X(k, def, doc) if (key == #k) { c.k = value; return true; }
        GALLIUM_SKIN_CATEGORIES (X)
       #undef X
        return false;
    }

    template <typename Fn>
    void forEachProperty (const juce::var& object, Fn&& fn)
    {
        if (auto* o = object.getDynamicObject())
            for (const auto& p : o->getProperties())
                fn (p.name.toString(), p.value);
    }

    juce::String hex2 (int v) { return juce::String::toHexString (v).paddedLeft ('0', 2); }

    const Skin* activeSkin = nullptr;
}

//==============================================================================
std::optional<juce::Colour> parseColour (const juce::String& text)
{
    auto t = text.trim();

    if (t.startsWithChar ('#'))
    {
        auto hex = t.substring (1);
        if (! hex.containsOnly ("0123456789abcdefABCDEF"))
            return std::nullopt;

        if (hex.length() == 3)  // #rgb
            hex = juce::String::charToString (hex[0]) + hex[0] + hex[1] + hex[1] + hex[2] + hex[2];

        if (hex.length() == 6)  // #rrggbb
            return juce::Colour ((juce::uint32) (0xff000000u | (juce::uint32) hex.getHexValue32()));

        if (hex.length() == 8)  // #rrggbbaa, as in CSS
        {
            const auto v = (juce::uint32) hex.getHexValue32();
            return juce::Colour ((juce::uint8) (v >> 24), (juce::uint8) (v >> 16), (juce::uint8) (v >> 8), (juce::uint8) v);
        }

        return std::nullopt;
    }

    // Plain colour names ("white", "transparentblack", ...)
    const auto named = juce::Colours::findColourForName (t, juce::Colour (0x00123456));
    if (named != juce::Colour (0x00123456))
        return named;

    return std::nullopt;
}

juce::String colourToString (juce::Colour c)
{
    auto s = "#" + hex2 (c.getRed()) + hex2 (c.getGreen()) + hex2 (c.getBlue());
    if (! c.isOpaque())
        s += hex2 (c.getAlpha());
    return s;
}

//==============================================================================
std::optional<juce::Colour> Skin::colourNamed (juce::StringRef keyRef) const
{
    const juce::String key (keyRef);
   #define X(k, def, doc) if (key == #k) return colours.k;
    GALLIUM_SKIN_COLOURS (X)
   #undef X
    return std::nullopt;
}

juce::Colour Skin::categoryColourFor (const juce::String& nodeName) const
{
    if (nodeName == "MIDI In" || nodeName == "Arpeggiator" || nodeName == "Audio to MIDI")
        return categories.io;
    if (nodeName == "Oscillator" || nodeName == "Sampler")
        return categories.source;
    if (nodeName == "Filter" || nodeName == "Shaper" || nodeName == "Delay" || nodeName == "Feedback")
        return categories.process;
    if (nodeName == "Audio Out" || nodeName == "Audio Input" || nodeName == "Audio In" || nodeName == "Graph Input" || nodeName == "Graph Output")
        return categories.io;
    if (nodeName == "Visualizer")
        return categories.display;
    if (nodeName == "Subgraph")
        return categories.subgraph;
    return categories.utility;
}

//==============================================================================
void applyJson (Skin& skin, const juce::var& json, juce::StringArray& warnings)
{
    if (! json.isObject())
    {
        warnings.add ("a skin file must contain a JSON object");
        return;
    }

    forEachProperty (json, [&] (const juce::String& key, const juce::var&)
    {
        if (! topLevelKeys().contains (key))
            warnings.add ("unknown key \"" + key + "\"");
    });

    if (json.hasProperty ("name"))        skin.name = json["name"].toString();
    if (json.hasProperty ("author"))      skin.author = json["author"].toString();
    if (json.hasProperty ("description")) skin.description = json["description"].toString();

    forEachProperty (json["font"], [&] (const juce::String& key, const juce::var& value)
    {
        const auto text = value.toString();
        if      (key == "family")     skin.font.family = text;
        else if (key == "file")       skin.font.file = text;
        else if (key == "boldFile")   skin.font.boldFile = text;
        else if (key == "italicFile") skin.font.italicFile = text;
        else if (key == "mono")       skin.font.mono = text;
        else warnings.add ("unknown font key \"" + key + "\"");
    });

    auto readColours = [&] (const char* section, auto&& setter)
    {
        forEachProperty (json[section], [&] (const juce::String& key, const juce::var& value)
        {
            const auto colour = parseColour (value.toString());
            if (! colour.has_value())
                warnings.add (juce::String (section) + "." + key + ": \"" + value.toString() + "\" is not a colour (use #rrggbb or #rrggbbaa)");
            else if (! setter (key, *colour))
                warnings.add ("unknown colour \"" + juce::String (section) + "." + key + "\"");
        });
    };

    readColours ("colours", [&] (const juce::String& k, juce::Colour c) { return setColourByKey (skin.colours, k, c); });
    readColours ("categories", [&] (const juce::String& k, juce::Colour c) { return setCategoryByKey (skin.categories, k, c); });

    forEachProperty (json["shape"], [&] (const juce::String& key, const juce::var& value)
    {
        if (! (value.isDouble() || value.isInt() || value.isInt64()))
        {
            warnings.add ("shape." + key + " must be a number");
            return;
        }

        const auto v = (float) (double) value;
        bool known = false;

       #define X(k, def, lo, hi, doc) \
        if (key == #k) \
        { \
            known = true; \
            if (v < (lo) || v > (hi)) \
                warnings.add ("shape." #k " must be between " + juce::String (lo) + " and " + juce::String (hi)); \
            skin.shape.k = juce::jlimit ((float) (lo), (float) (hi), v); \
        }
        GALLIUM_SKIN_SHAPE (X)
       #undef X

        if (! known)
            warnings.add ("unknown shape key \"" + key + "\"");
    });

    forEachProperty (json["style"], [&] (const juce::String& key, const juce::var& value)
    {
        for (const auto& c : choices())
        {
            if (key != c.key)
                continue;

            const auto index = c.options.indexOf (value.toString().trim(), true);
            if (index < 0)
                warnings.add ("style." + key + " must be one of: " + c.options.joinIntoString (", "));
            else
                c.set (skin, index);
            return;
        }

        warnings.add ("unknown style key \"" + key + "\"");
    });
}

juce::var toJson (const Skin& skin)
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("format", "gallium-skin");
    root->setProperty ("version", 1);
    root->setProperty ("name", skin.name);
    root->setProperty ("author", skin.author);
    root->setProperty ("description", skin.description);

    auto* font = new juce::DynamicObject();
    font->setProperty ("family", skin.font.family);
    font->setProperty ("file", skin.font.file);
    font->setProperty ("boldFile", skin.font.boldFile);
    font->setProperty ("italicFile", skin.font.italicFile);
    font->setProperty ("mono", skin.font.mono);
    root->setProperty ("font", font);

    auto* colours = new juce::DynamicObject();
   #define X(k, def, doc) colours->setProperty (#k, colourToString (skin.colours.k));
    GALLIUM_SKIN_COLOURS (X)
   #undef X
    root->setProperty ("colours", colours);

    auto* categories = new juce::DynamicObject();
   #define X(k, def, doc) categories->setProperty (#k, colourToString (skin.categories.k));
    GALLIUM_SKIN_CATEGORIES (X)
   #undef X
    root->setProperty ("categories", categories);

    auto* shape = new juce::DynamicObject();
   #define X(k, def, lo, hi, doc) shape->setProperty (#k, std::round ((double) skin.shape.k * 1000.0) / 1000.0);
    GALLIUM_SKIN_SHAPE (X)
   #undef X
    root->setProperty ("shape", shape);

    auto* style = new juce::DynamicObject();
    for (const auto& c : choices())
        style->setProperty (c.key, c.options[c.get (skin)]);
    root->setProperty ("style", style);

    return juce::var (root);
}

juce::String describeKeysAsMarkdown()
{
    const Skin d;
    juce::String md;

    md << "### colours\n\n| Key | Default | Used for |\n|---|---|---|\n";
   #define X(k, def, doc) md << "| `" #k "` | `" << colourToString (d.colours.k) << "` | " << juce::String (doc).replace ("|", "\\|") << " |\n";
    GALLIUM_SKIN_COLOURS (X)
   #undef X

    md << "\n### categories\n\nThe colour a node's title takes (see `style.nodeTitle`).\n\n| Key | Default | Nodes |\n|---|---|---|\n";
   #define X(k, def, doc) md << "| `" #k "` | `" << colourToString (d.categories.k) << "` | " << doc << " |\n";
    GALLIUM_SKIN_CATEGORIES (X)
   #undef X

    md << "\n### shape\n\n| Key | Default | Range | Used for |\n|---|---|---|---|\n";
   #define X(k, def, lo, hi, doc) md << "| `" #k "` | " << juce::String (d.shape.k) << " | " << juce::String (lo) << " – " << juce::String (hi) << " | " << doc << " |\n";
    GALLIUM_SKIN_SHAPE (X)
   #undef X

    md << "\n### style\n\n| Key | Default | Values | What they look like |\n|---|---|---|---|\n";
    for (const auto& c : choices())
    {
        juce::StringArray quoted;
        for (const auto& o : c.options)
            quoted.add ("`" + o + "`");
        md << "| `" << c.key << "` | `" << c.options[c.get (d)] << "` | " << quoted.joinIntoString (", ") << " | " << c.description << " |\n";
    }

    return md;
}

//==============================================================================
const Skin& get()
{
    static const Skin defaultSkin;
    return activeSkin != nullptr ? *activeSkin : defaultSkin;
}

void setActive (const Skin* skin)
{
    activeSkin = skin;
}

//==============================================================================
float contrast (juce::Colour a, juce::Colour b)
{
    const auto luminance = [] (juce::Colour c)
    {
        const auto linear = [] (float v) { return v <= 0.04f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
        return 0.2126f * linear (c.getFloatRed()) + 0.7152f * linear (c.getFloatGreen()) + 0.0722f * linear (c.getFloatBlue()) + 0.05f;
    };
    const float x = luminance (a), y = luminance (b);
    return juce::jmax (x, y) / juce::jmin (x, y);
}

void fillShaded (juce::Graphics& g, const juce::Path& shape, juce::Rectangle<float> bounds, juce::Colour base, float amount)
{
    if (amount <= 0.0f)
        g.setColour (base);
    else
        g.setGradientFill (juce::ColourGradient (base.brighter (amount), 0.0f, bounds.getY(),
                                                 base.darker (amount * 1.4f), 0.0f, bounds.getBottom(), false));
    g.fillPath (shape);
}

void drawGraphHandle (juce::Graphics& g, juce::Point<float> centre, float radius, bool editable, bool active)
{
    const auto& c = get().colours;
    if (active && editable)
    {
        radius += 1.5f;
        g.setColour (c.accent.withAlpha (0.3f));
        g.fillEllipse (juce::Rectangle<float> (radius * 2.0f + 8.0f, radius * 2.0f + 8.0f).withCentre (centre));
    }

    const auto circle = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre);
    g.setColour (editable ? c.thumb : c.display);
    g.fillEllipse (circle);
    g.setColour (editable ? c.trace : c.textDim);
    g.drawEllipse (circle, 1.3f);
}

void drawPortDot (juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour colour, bool driven)
{
    const auto& s = get();
    const auto style = s.style.ports;

    // The port's outline in its style's shape.
    auto shapeFor = [style] (juce::Rectangle<float> r)
    {
        juce::Path p;
        switch (style)
        {
            case PortStyle::square:  p.addRoundedRectangle (r, juce::jmin (1.5f, r.getWidth() * 0.2f)); break;
            case PortStyle::diamond:
                p.startNewSubPath (r.getCentreX(), r.getY());
                p.lineTo (r.getRight(), r.getCentreY());
                p.lineTo (r.getCentreX(), r.getBottom());
                p.lineTo (r.getX(), r.getCentreY());
                p.closeSubPath();
                break;
            case PortStyle::bar:
            {
                const auto b = r.withSizeKeepingCentre (r.getWidth() * 0.5f, r.getHeight() + 2.0f);
                p.addRoundedRectangle (b, b.getWidth() * 0.5f);
                break;
            }
            default: p.addEllipse (r); break;
        }
        return p;
    };

    if (style == PortStyle::led)
    {
        // A glowing dot: soft rings of the colour, a bright centre.
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (colour.withMultipliedAlpha ((driven ? 0.16f : 0.08f) * (float) (4 - i)));
            g.fillEllipse (bounds.expanded ((float) i * 1.6f));
        }
        g.setColour (driven ? colour : colour.withMultipliedAlpha (0.55f));
        g.fillEllipse (bounds);
        g.setColour (juce::Colours::white.withAlpha (driven ? 0.7f : 0.35f));
        g.fillEllipse (bounds.reduced (bounds.getWidth() * 0.32f));
        return;
    }

    if (s.shape.portHalo > 0.0f)
    {
        g.setColour (colour.withMultipliedAlpha (s.shape.portHalo));
        g.fillPath (shapeFor (bounds.expanded (2.0f)));
    }

    const bool hollow = ! driven && (style == PortStyle::ring || style == PortStyle::square || style == PortStyle::diamond);
    const auto path = shapeFor (bounds);

    if (! hollow)
    {
        g.setColour (colour);
        g.fillPath (path);

        if (s.shape.lighting > 0.0f && style != PortStyle::bar)
        {
            g.setColour (juce::Colours::white.withAlpha (juce::jmin (0.45f, s.shape.lighting * 5.0f)));
            g.fillEllipse (bounds.reduced (bounds.getWidth() * 0.32f).translated (-0.6f, -0.6f));
        }
    }
    else
    {
        g.setColour (s.colours.nodeBody);
        g.fillPath (path);
        g.setColour (colour);
        g.strokePath (shapeFor (bounds.reduced (0.75f)), juce::PathStrokeType (1.5f));
    }
}

void drawMidiSocket (juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour colour, bool filled)
{
    const auto r = bounds.expanded (1.0f);
    const float corner = 2.5f;
    g.setColour (colour.withMultipliedAlpha (0.22f));
    g.fillRoundedRectangle (r.expanded (2.0f), corner + 1.5f);
    if (filled)
    {
        g.setColour (colour);
        g.fillRoundedRectangle (r, corner);
        g.setColour (get().colours.nodeBody.withMultipliedAlpha (0.85f));
        g.fillEllipse (r.withSizeKeepingCentre (3.0f, 3.0f));
    }
    else
    {
        g.setColour (get().colours.nodeBody);
        g.fillRoundedRectangle (r, corner);
        g.setColour (colour);
        g.drawRoundedRectangle (r.reduced (0.75f), corner, 1.5f);
    }
}

void drawShadow (juce::Graphics& g, juce::Rectangle<float> area, float cornerRadius, float spread, float strength, int steps)
{
    const auto& s = get();
    const float alpha = s.shape.shadow * strength;
    if (alpha <= 0.0f)
        return;

    // A few concentric rounded rectangles at falling opacity: cheap enough
    // to draw under every node on every repaint, soft enough to read as depth.
    // Fewer of them make the same darkness: each is that much stronger.
    const float each = alpha * 0.35f * 5.0f / (float) steps;
    for (int i = steps; i >= 1; --i)
    {
        const float t = (float) i / (float) (steps + 1);
        const auto r = area.expanded (spread * t * 0.6f).translated (0.0f, spread * 0.25f);
        g.setColour (s.colours.shadow.withMultipliedAlpha (each * (1.0f - t)));
        g.fillRoundedRectangle (r, cornerRadius + spread * t * 0.6f);
    }
}

namespace
{
    float toggleCorner (const Skin& s, juce::Rectangle<float> bounds)
    {
        switch (s.style.toggles)
        {
            case ToggleStyle::box:       return juce::jmin (s.shape.fieldCorner, bounds.getHeight() * 0.5f);
            case ToggleStyle::underline: return 0.0f;
            default:                     return bounds.getHeight() * 0.5f;
        }
    }
}

void drawToggleTrack (juce::Graphics& g, juce::Rectangle<float> bounds)
{
    const auto& s = get();
    const float r = toggleCorner (s, bounds);

    if (s.style.toggles == ToggleStyle::underline)
    {
        // No track: just a hairline under the segments.
        g.setColour (s.colours.fieldBorder);
        g.fillRect (bounds.withTop (bounds.getBottom() - 1.0f));
        return;
    }

    g.setColour (s.colours.toggle);
    g.fillRoundedRectangle (bounds, r);

    if (s.style.toggles == ToggleStyle::inset)
    {
        // Recessed: a shadow along the inside top edge, a highlight along the bottom.
        g.saveState();
        juce::Path clip;
        clip.addRoundedRectangle (bounds, r);
        g.reduceClipRegion (clip);
        g.setGradientFill (juce::ColourGradient (s.colours.shadow.withAlpha (0.45f), 0.0f, bounds.getY(),
                                                 s.colours.shadow.withAlpha (0.0f), 0.0f, bounds.getY() + 5.0f, false));
        g.fillRect (bounds);
        g.restoreState();
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawRoundedRectangle (bounds.translated (0.0f, 0.5f).reduced (0.5f), r, 1.0f);
    }

    if (s.shape.toggleOutline > 0.0f)
    {
        g.setColour (s.colours.fieldBorder);
        g.drawRoundedRectangle (bounds.reduced (s.shape.toggleOutline * 0.5f), r, s.shape.toggleOutline);
    }
}

void drawToggleSelection (juce::Graphics& g, juce::Rectangle<float> bounds)
{
    const auto& s = get();
    const float r = toggleCorner (s, bounds);
    const auto colour = s.colours.toggleSelected;

    switch (s.style.toggles)
    {
        case ToggleStyle::underline:
            g.setColour (colour.withMultipliedAlpha (0.12f));
            g.fillRect (bounds);
            g.setColour (colour);
            g.fillRoundedRectangle (bounds.withTop (bounds.getBottom() - 2.5f).reduced (2.0f, 0.0f), 1.0f);
            return;

        case ToggleStyle::outline:
            g.setColour (colour.withMultipliedAlpha (0.14f));
            g.fillRoundedRectangle (bounds, r);
            g.setColour (colour);
            g.drawRoundedRectangle (bounds.reduced (0.75f), r, 1.5f);
            return;

        case ToggleStyle::inset:
        {
            g.setColour (s.colours.shadow.withMultipliedAlpha (0.5f));
            g.fillRoundedRectangle (bounds.translated (0.0f, 1.0f), r);
            juce::Path p;
            p.addRoundedRectangle (bounds, r);
            fillShaded (g, p, bounds, colour, juce::jmax (0.12f, s.shape.toggleGloss));
            g.setColour (juce::Colours::white.withAlpha (0.25f));
            g.drawHorizontalLine ((int) bounds.getY() + 1, bounds.getX() + r * 0.6f, bounds.getRight() - r * 0.6f);
            return;
        }

        case ToggleStyle::pill:
        case ToggleStyle::box:
        default:
        {
            juce::Path p;
            p.addRoundedRectangle (bounds, r);
            fillShaded (g, p, bounds, colour, s.shape.toggleGloss);

            if (s.shape.toggleOutline > 0.0f)
            {
                g.setColour (juce::Colours::white.withAlpha (0.18f));
                g.drawRoundedRectangle (bounds.reduced (0.5f), r, 1.0f);
            }
            return;
        }
    }
}

juce::Colour toggleSelectedTextColour()
{
    const auto& s = get();
    return s.style.toggles == ToggleStyle::underline || s.style.toggles == ToggleStyle::outline
               ? s.colours.toggleSelected
               : s.colours.toggleTextSelected;
}

const juce::StringArray& builtInFontFamilies()
{
    static const juce::StringArray families { "Inter", "Rajdhani", "Space Mono", "Silkscreen", "Barlow Condensed", "Varela Round" };
    return families;
}

void drawDisplayBackground (juce::Graphics& g, juce::Rectangle<float> bounds, float cornerRadius)
{
    const auto& s = get();
    juce::Path p;
    p.addRoundedRectangle (bounds, cornerRadius);
    fillShaded (g, p, bounds, s.colours.display, s.shape.lighting * 0.6f);
}

void drawDisplayBorder (juce::Graphics& g, juce::Rectangle<float> bounds, float cornerRadius)
{
    g.setColour (get().colours.displayBorder);
    g.drawRoundedRectangle (bounds.reduced (0.5f), cornerRadius, 1.0f);
}

} // namespace gallium::skin
