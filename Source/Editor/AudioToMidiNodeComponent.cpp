#include "AudioToMidiNodeComponent.h"

#include "GalliumLookAndFeel.h"
#include "NodeGraphCanvas.h"
#include "Skin.h"

#include <cmath>

namespace gallium::editor
{

using gallium::AudioToMidiNode;
using Measure = AudioToMidiNode::Measure;
using Scale = AudioToMidiNode::Scale;

namespace
{
    // Middle C as C3, as most DAWs name it.
    juce::String noteName (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }

    /** "C3", "f#2", "Bb-1" or "60"; -1 if it's none of those. */
    int noteFromText (const juce::String& text)
    {
        const auto t = text.trim();
        if (t.isEmpty())
            return -1;
        if (t.containsOnly ("0123456789."))
            return juce::jlimit (0, 127, juce::roundToInt (t.getDoubleValue()));

        const int nameLength = t.length() > 1 && (t[1] == '#' || t[1] == 'b') ? 2 : 1;
        const int key = AudioToMidiNode::keyFromText (t.substring (0, nameLength));
        const auto octave = t.substring (nameLength).trim();
        if (key < 0 || ! octave.containsOnly ("-0123456789"))
            return -1;
        return juce::jlimit (0, 127, key + 12 * ((octave.isEmpty() ? 3 : octave.getIntValue()) + 2));
    }

    float levelInDb (float gain) { return juce::Decibels::gainToDecibels (gain, -100.0f); }

    /** The next of 0.25, 0.5, 1, 2, 5, 10, 20, 50, ... that holds `size`. */
    float scaleFor (float size)
    {
        for (const float s : { 0.25f, 0.5f, 1.0f })
            if (size <= s)
                return s;
        for (float decade = 1.0f; decade < 1.0e6f; decade *= 10.0f)
            for (const float s : { 2.0f, 5.0f, 10.0f })
                if (size <= s * decade)
                    return s * decade;
        return 1.0e6f;
    }
}

// -- ThresholdPicture ---------------------------------------------------------------------

ThresholdPicture::ThresholdPicture (AudioToMidiNode& n) : node (n)
{
    setTooltip ("What it hears. Drag the line to set Threshold: a note starts when the sound passes it. The marks along the top are the notes it played.");
    startTimerHz (30);
}

ThresholdPicture::~ThresholdPicture() { stopTimer(); }

bool ThresholdPicture::canDrag() const
{
    return node.thresholdInput.mode.load (std::memory_order_relaxed) == gallium::InputSourceMode::constant;
}

juce::Rectangle<float> ThresholdPicture::area() const
{
    return getLocalBounds().toFloat().reduced (2.0f, 2.0f).withTrimmedTop (8.0f).withTrimmedRight (10.0f);
}

float ThresholdPicture::yFor (float value) const
{
    const auto a = area();
    const float up = node.measure.load (std::memory_order_relaxed) == Measure::level
                       ? (value - AudioToMidiNode::minThresholdDb) / -AudioToMidiNode::minThresholdDb
                       : 0.5f + 0.5f * value / scale;
    return a.getBottom() - juce::jlimit (0.0f, 1.0f, up) * a.getHeight();
}

float ThresholdPicture::valueAt (float y) const
{
    const auto a = area();
    const float up = juce::jlimit (0.0f, 1.0f, (a.getBottom() - y) / juce::jmax (1.0f, a.getHeight()));
    return node.measure.load (std::memory_order_relaxed) == Measure::level
             ? AudioToMidiNode::minThresholdDb * (1.0f - up)
             : (2.0f * up - 1.0f) * scale;
}

void ThresholdPicture::timerCallback()
{
    if (NodeComponent::isHiddenInOverview (*this))
        return;

    const auto count = node.getColumnCount();
    const auto measure = node.measure.load (std::memory_order_relaxed);
    const bool byHand = canDrag();
    const float threshold = byHand ? node.thresholdInput.constantValue.load() : node.getLastThreshold();
    if (count == lastCount && measure == lastMeasure && juce::exactlyEqual (threshold, lastThreshold))
        return;
    lastCount = count;
    lastMeasure = measure;
    lastThreshold = threshold;

    if (measure == Measure::value)
    {
        float size = std::abs (threshold);
        for (int age = 0; age < AudioToMidiNode::numColumns; ++age)
        {
            const auto column = node.getColumn (age);
            size = juce::jmax (size, std::abs (column.low), std::abs (column.high));
        }
        // Grows at once; shrinks only once there's plenty of room, and never
        // under the mouse.
        if (size > scale || (size < 0.3f * scale && ! isMouseButtonDown()))
            setScale (scaleFor (size > 0.0f ? size : 1.0f));
    }
    repaint();
}

void ThresholdPicture::makeRoomFor (float value)
{
    if (std::abs (value) > scale)
        setScale (scaleFor (std::abs (value)));
}

void ThresholdPicture::setScale (float newScale)
{
    if (juce::exactlyEqual (newScale, scale))
        return;
    scale = newScale;
    if (onScaleChanged)
        onScaleChanged();
}

void ThresholdPicture::mouseMove (const juce::MouseEvent&)
{
    setMouseCursor (canDrag() ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
}

void ThresholdPicture::mouseDown (const juce::MouseEvent& e) { mouseDrag (e); }

void ThresholdPicture::mouseDrag (const juce::MouseEvent& e)
{
    if (! canDrag() || onThresholdDragged == nullptr)
        return;
    onThresholdDragged (valueAt (e.position.y));
    repaint();
}

void ThresholdPicture::paint (juce::Graphics& g)
{
    const auto& skin = gallium::skin::get();
    const auto& c = skin.colours;
    const auto bounds = getLocalBounds().toFloat();
    const float corner = juce::jmin (skin.shape.fieldCorner, 5.0f);
    gallium::skin::drawDisplayBackground (g, bounds, corner);

    const auto a = area();
    const bool inDb = node.measure.load (std::memory_order_relaxed) == Measure::level;
    const float threshold = lastThreshold > 1.0e8f ? node.thresholdInput.constantValue.load() : lastThreshold;
    const float line = yFor (threshold);
    const float width = a.getWidth() / (float) AudioToMidiNode::numColumns;

    g.setColour (c.displayGrid);
    if (inDb)
        for (const float db : { -48.0f, -36.0f, -24.0f, -12.0f })
            g.fillRect (juce::Rectangle<float> (a.getX(), yFor (db) - 0.5f, a.getWidth(), 1.0f));
    else
        g.fillRect (juce::Rectangle<float> (a.getX(), yFor (0.0f) - 0.5f, a.getWidth(), 1.0f));

    // What came in: brighter where it's past the line.
    juce::RectangleList<float> under, over, notes;
    float noteEnd = -1.0f; // the right end of the mark being drawn, going back in time
    for (int age = 0; age < AudioToMidiNode::numColumns; ++age)
    {
        const auto column = node.getColumn (age);
        const float right = a.getRight() - width * (float) age, left = right - width;
        const float high = inDb ? levelInDb (juce::jmax (std::abs (column.low), std::abs (column.high))) : column.high;
        const float top = yFor (high), bottom = inDb ? a.getBottom() : juce::jmax (top + 1.4f, yFor (column.low));
        const auto bar = juce::Rectangle<float>::leftTopRightBottom (left, top, right, bottom);
        if (top < line)
        {
            over.addWithoutMerging (bar.withBottom (juce::jmin (bottom, line)));
            if (bottom > line)
                under.addWithoutMerging (bar.withTop (line));
        }
        else if (bottom - top > 0.0f)
        {
            under.addWithoutMerging (bar);
        }

        if (column.note && noteEnd < 0.0f)
            noteEnd = right;
        if (noteEnd >= 0.0f && (column.starts || ! column.note || age == AudioToMidiNode::numColumns - 1))
        {
            const float from = column.note ? left : right;
            notes.addWithoutMerging (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (from + 0.5f, noteEnd - 1.5f), 3.0f, noteEnd - 0.5f, 7.5f));
            noteEnd = -1.0f;
        }
    }
    g.setColour (c.trace.withMultipliedAlpha (0.45f));
    g.fillRectList (under);
    g.setColour (c.trace);
    g.fillRectList (over);
    g.setColour (c.portMidi);
    g.fillRectList (notes);

    // The line, with a handle at its end.
    const auto lineColour = c.traceAlt.withMultipliedAlpha (canDrag() ? 1.0f : 0.5f);
    g.setColour (lineColour);
    g.fillRect (juce::Rectangle<float> (bounds.getX() + 1.0f, line - 0.65f, a.getRight() - bounds.getX(), 1.3f));
    juce::Path handle;
    handle.addTriangle (a.getRight(), line, bounds.getRight() - 2.0f, line - 4.5f, bounds.getRight() - 2.0f, line + 4.5f);
    g.fillPath (handle);

    if (! inDb)
    {
        // What the top and bottom stand for, where the line isn't.
        g.setFont (juce::FontOptions (9.0f));
        g.setColour (c.displayText);
        const auto text = [this] (bool negative) { return (negative ? "-" : "") + juce::String (scale, scale < 1.0f ? 2 : 0).trimCharactersAtEnd (scale < 1.0f ? "0" : ""); };
        const auto label = juce::Rectangle<float> (a.getX() + 2.0f, 0.0f, 40.0f, 10.0f);
        if (line > a.getY() + 14.0f)
            g.drawText (text (false), label.withY (a.getY()), juce::Justification::topLeft, false);
        if (line < a.getBottom() - 14.0f)
            g.drawText (text (true), label.withBottomY (a.getBottom()), juce::Justification::bottomLeft, false);
    }

    gallium::skin::drawDisplayBorder (g, bounds, corner);
}

// -- AudioToMidiNodeComponent ----------------------------------------------------------------

AudioToMidiNodeComponent::AudioToMidiNodeComponent (AudioToMidiNode& listenerNode, MacroLinkController& linkController)
    : NodeComponent (listenerNode), listener (listenerNode), picture (listenerNode),
      thresholdSlider (listener.thresholdInput, linkController),
      noteSlider (listener.noteInput, linkController),
      velocitySlider (listener.velocityInput, linkController)
{
    nodeWidth = 220;
    otherThreshold = listener.measure.load() == Measure::level ? 0.0f : AudioToMidiNode::defaultThresholdDb;

    const auto setUpSlider = [this] (juce::Slider& slider, const juce::String& caption, const juce::String& tooltip)
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 52, 20);
        if (caption.isNotEmpty())
            setSliderCaption (slider, caption);
        slider.setTooltip (tooltip);
        addAndMakeVisible (slider);
    };

    picture.onThresholdDragged = [this] (float v) { thresholdSlider.setValue ((double) v); };
    picture.onScaleChanged = [this] { showMeasure(); };
    addAndMakeVisible (picture);

    // -- When --
    setUpSlider (thresholdSlider, "Threshold", "A note starts when the signal passes this, and lasts while it stays above");
    thresholdSlider.onValueChange = [this] { listener.thresholdInput.constantValue = (float) thresholdSlider.getValue(); };
    thresholdSlider.valueFromTextFunction = [this] (const juce::String& text)
    {
        const double v = text.retainCharacters ("0123456789.-").getDoubleValue();
        if (listener.measure.load() == Measure::value)
            picture.makeRoomFor ((float) v);
        return v;
    };

    measureToggle.setSelectedIndex ((int) listener.measure.load());
    measureToggle.onChange = [this] (int index)
    {
        thresholdSlider.forceDetach(); // its numbers mean something else now
        const float before = listener.thresholdInput.constantValue.load();
        listener.thresholdInput.constantValue = otherThreshold;
        otherThreshold = before;
        listener.measure = (Measure) index;
        showMeasure();
    };
    addAndMakeVisible (measureToggle);

    // -- Which note --
    noteToggle.setSelectedIndex (listener.followPitch.load() ? 1 : 0);
    noteToggle.onChange = [this] (int index)
    {
        listener.followPitch = index == 1;
        if (index == 1 && listener.measure.load() == Measure::value)
            measureToggle.setSelectedIndex ((int) Measure::level, juce::sendNotification); // a voice is heard by its level
        showNoteChoice();
    };
    addAndMakeVisible (noteToggle);

    setUpSlider (noteSlider, {}, "The note it plays. Wire something into Note to change it from one to the next.");
    noteSlider.setRange (0.0, 127.0, 1.0);
    noteSlider.textFromValueFunction = [] (double v) { return noteName (juce::jlimit (0, 127, juce::roundToInt (v))); };
    noteSlider.valueFromTextFunction = [this] (const juce::String& text)
    {
        const int note = noteFromText (text);
        return note >= 0 ? (double) note : noteSlider.getValue();
    };
    noteSlider.setValue (listener.noteInput.constantValue.load(), juce::dontSendNotification);
    noteSlider.setDoubleClickReturnValue (true, 60.0);
    noteSlider.onValueChange = [this] { listener.noteInput.constantValue = (float) noteSlider.getValue(); };
    noteSlider.updateText();

    heardLabel.setFont (juce::FontOptions (13.0f));
    heardLabel.setMinimumHorizontalScale (0.8f);
    heardLabel.setInterceptsMouseClicks (false, false);
    addChildComponent (heardLabel);

    setUpSlider (velocitySlider, "Velocity", "How hard it plays each note. At 0% it plays none.");
    velocitySlider.setRange (0.0, 1.0, 0.01);
    velocitySlider.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
    velocitySlider.valueFromTextFunction = [] (const juce::String& text) { return text.retainCharacters ("0123456789.").getDoubleValue() / 100.0; };
    velocitySlider.setValue (listener.velocityInput.constantValue.load(), juce::dontSendNotification);
    velocitySlider.setDoubleClickReturnValue (true, 0.8);
    velocitySlider.onValueChange = [this] { listener.velocityInput.constantValue = (float) velocitySlider.getValue(); };
    velocitySlider.updateText();

    // Item ids are the values plus one.
    for (int k = 0; k < 12; ++k)
        keyBox.addItem (AudioToMidiNode::keyName (k), k + 1);
    keyBox.setTooltip ("The key it keeps the notes in");
    keyBox.onChange = [this] { if (const int id = keyBox.getSelectedId(); id > 0) listener.key = id - 1; };
    addChildComponent (keyBox);
    for (int i = 0; i < AudioToMidiNode::numScales; ++i)
    {
        scaleBox.addItem (AudioToMidiNode::scaleName ((Scale) i), i + 1);
        if (i == 0)
            scaleBox.addSeparator();
    }
    scaleBox.setTooltip ("Moves each note to the nearest one in this scale");
    scaleBox.onChange = [this]
    {
        if (const int id = scaleBox.getSelectedId(); id > 0)
            listener.scale = (Scale) (id - 1);
        showScale();
    };
    addAndMakeVisible (scaleBox);

    valuesToggle.onClick = [this]
    {
        listener.showValues = valuesToggle.getToggleState();
        updateSize();
        if (auto* parent = getParentComponent())
            parent->repaint(); // cables move with the outputs
    };
    addAndMakeVisible (valuesToggle);

    showMeasure();
    showNoteChoice();
    showScale();
    update();
    watch.startTimerHz (15);
    updateSize();
}

void AudioToMidiNodeComponent::showMeasure()
{
    const bool inDb = listener.measure.load() == Measure::level;
    const double value = listener.thresholdInput.constantValue.load();
    thresholdSlider.setTextValueSuffix (inDb ? " dB" : "");
    if (inDb)
        thresholdSlider.setRange ((double) AudioToMidiNode::minThresholdDb, 0.0, 0.1);
    else
        thresholdSlider.setRange (-(double) picture.getScale(), (double) picture.getScale(), 0.0);
    thresholdSlider.getProperties().set ("fillFrom", inDb ? (double) AudioToMidiNode::minThresholdDb : 0.0);
    thresholdSlider.setNumDecimalPlacesToDisplay (inDb ? 1 : 2);
    thresholdSlider.setDoubleClickReturnValue (true, inDb ? (double) AudioToMidiNode::defaultThresholdDb : 0.0);
    thresholdSlider.setValue (value, juce::dontSendNotification);
    thresholdSlider.updateText();
    measureToggle.setSelectedIndex (inDb ? 0 : 1);
    picture.repaint();
}

void AudioToMidiNodeComponent::showNoteChoice()
{
    const bool following = listener.followPitch.load();
    noteToggle.setSelectedIndex (following ? 1 : 0);
    noteSlider.setVisible (! following);
    heardLabel.setVisible (following);
    measureToggle.setEnabled (! following);
    measureToggle.setAlpha (following ? 0.5f : 1.0f);
    update();
}

void AudioToMidiNodeComponent::showScale()
{
    const auto scale = listener.scale.load();
    scaleBox.setSelectedId ((int) scale + 1, juce::dontSendNotification);
    keyBox.setSelectedId (listener.key.load() + 1, juce::dontSendNotification);
    keyBox.setVisible (scale != Scale::any);
    resized();
}

void AudioToMidiNodeComponent::update()
{
    if (NodeComponent::isHiddenInOverview (heardLabel))
        return;

    if (listener.followPitch.load())
    {
        // "E3, 12 cents flat": the note it's nearest, whatever the scale makes of it.
        juce::String text = "Listening";
        if (const float heard = listener.getHeardNote(); heard >= 0.0f)
        {
            const int nearest = juce::roundToInt (heard);
            const int cents = juce::roundToInt ((heard - (float) nearest) * 100.0f);
            text = "Hears " + noteName (nearest);
            if (std::abs (cents) >= 5)
                text << ", " << std::abs (cents) << " cents " << (cents > 0 ? "sharp" : "flat");
        }
        heardLabel.setText (text, juce::dontSendNotification);
        heardLabel.setColour (juce::Label::textColourId, gallium::skin::get().colours.textSecondary);
    }
    updateValuesToggle();
}

int AudioToMidiNodeComponent::getVisibleOutputCount() const
{
    return listener.showValues || valueWired ? (int) listener.outputs.size() : 1;
}

void AudioToMidiNodeComponent::updateValuesToggle()
{
    // As on a MIDI In: once one is wired they stay shown, so no cable is left hanging.
    const int shownBefore = getVisibleOutputCount();
    valueWired = false;
    if (auto* canvas = dynamic_cast<NodeGraphCanvas*> (getParentComponent()))
        for (auto& n : canvas->getGraph().getNodes())
            for (auto& in : n->inputs)
                valueWired = valueWired || (in->mode.load() == gallium::InputSourceMode::connection
                                            && in->sourceNode.load() == &listener && in->sourceOutputIndex.load() > 0);

    valuesToggle.setEnabled (! valueWired);
    valuesToggle.setToggleState (listener.showValues || valueWired, juce::dontSendNotification);
    valuesToggle.setTooltip (valueWired ? "Shown while a value is wired to something"
                                        : "Show the pitch, gate, velocity and number of the note playing, and the pitch it heard, as outputs to wire into anything");
    if (getVisibleOutputCount() != shownBefore)
    {
        updateSize();
        if (auto* parent = getParentComponent())
            parent->repaint();
    }
}

void AudioToMidiNodeComponent::paint (juce::Graphics& g)
{
    NodeComponent::paint (g);
    if (isOverview())
        return;

    // Captions like the sliders' own (see drawSliderCaption()).
    const auto& s = gallium::skin::get();
    const bool upper = s.style.captions == gallium::skin::CaptionStyle::upper;
    auto font = juce::Font (juce::FontOptions (s.shape.captionFontSize, upper ? juce::Font::bold : juce::Font::plain));
    if (upper)
        font = font.withExtraKerningFactor (0.06f);
    g.setFont (font);
    g.setColour (s.colours.textDim);
    g.drawText (upper ? "NOTE" : "Note", noteCaption, juce::Justification::centredLeft, true);
    g.drawText (upper ? "KEEP NOTES IN" : "Keep notes in", scaleCaption, juce::Justification::centredLeft, true);
}

int AudioToMidiNodeComponent::getExtraContentHeight() const
{
    return 6 + 72 + 6                               // picture
         + sliderRowHeight + 6                      // Threshold
         + sliderCaptionHeight + 22 + 4 + 22 + 6    // Note
         + sliderRowHeight + 6                      // Velocity
         + sliderCaptionHeight + 22 + 4             // key and scale
         + 22 + 6;                                  // Show values
}

void AudioToMidiNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 0);
    area.removeFromTop (6);
    picture.setBounds (area.removeFromTop (72));
    area.removeFromTop (6);

    auto row = area.removeFromTop (sliderRowHeight);
    measureToggle.setBounds (row.removeFromRight (82).withTrimmedTop (sliderCaptionHeight));
    row.removeFromRight (6);
    thresholdSlider.setBounds (row);
    area.removeFromTop (6);

    noteCaption = area.removeFromTop (sliderCaptionHeight).withTrimmedLeft (3);
    noteToggle.setBounds (area.removeFromTop (22));
    area.removeFromTop (4);
    row = area.removeFromTop (22);
    noteSlider.setBounds (row);
    heardLabel.setBounds (row);
    area.removeFromTop (6);

    velocitySlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);

    scaleCaption = area.removeFromTop (sliderCaptionHeight).withTrimmedLeft (3);
    row = area.removeFromTop (22);
    if (keyBox.isVisible())
    {
        keyBox.setBounds (row.removeFromLeft (58));
        row.removeFromLeft (6);
    }
    scaleBox.setBounds (row);
    area.removeFromTop (4);
    valuesToggle.setBounds (area.removeFromTop (22));
}

} // namespace gallium::editor
