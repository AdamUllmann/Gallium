#include "MidiInNodeComponent.h"
#include "NodeComponent.h"

#include "GalliumLookAndFeel.h"
#include "NodeGraphCanvas.h"
#include "Skin.h"

namespace gallium::editor
{

namespace
{
    // Middle C as C3, as most DAWs name it.
    juce::String noteName (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }

    bool isBlackKey (int note)
    {
        const int pc = note % 12;
        return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
    }
}

// -- MidiRangeStrip --------------------------------------------------------------------

MidiRangeStrip::MidiRangeStrip (gallium::MidiInNode& node) : midiIn (node)
{
    setTooltip ("Drag the handles to choose which keys this MIDI In listens to; double-click for every key");
    startTimerHz (30);
}

MidiRangeStrip::~MidiRangeStrip()
{
    stopTimer();
}

void MidiRangeStrip::timerCallback()
{
    if (NodeComponent::isHiddenInOverview (*this))
        return; // not drawn: see NodeComponent::isHiddenInOverview()

    std::bitset<128> now;
    for (int n = 0; n < 128; ++n)
        if (midiIn.isKeyPressed (n))
            now.set ((size_t) n);

    if (now != shownKeys)
    {
        shownKeys = now;
        repaint();
    }
}

float MidiRangeStrip::xForNote (float note) const
{
    return 3.0f + note / 128.0f * ((float) getWidth() - 6.0f);
}

int MidiRangeStrip::noteAt (float x) const
{
    return juce::jlimit (0, 127, (int) std::floor ((x - 3.0f) / ((float) getWidth() - 6.0f) * 128.0f));
}

int MidiRangeStrip::handleNear (float x) const
{
    const float lo = xForNote ((float) midiIn.lowNote.load());
    const float hi = xForNote ((float) midiIn.highNote.load() + 1.0f);
    const float dLo = std::abs (x - lo), dHi = std::abs (x - hi);
    if (juce::jmin (dLo, dHi) > 8.0f)
        return -1;
    return dLo <= dHi ? 0 : 1;
}

void MidiRangeStrip::paint (juce::Graphics& g)
{
    const auto& skin = gallium::skin::get();
    const auto& c = skin.colours;
    const auto keys = getLocalBounds().toFloat().reduced (3.0f, 4.0f);
    const float corner = juce::jmin (3.0f, skin.shape.fieldCorner);

    // The keys: a light slot per white key, a dark one per black key.
    g.saveState();
    juce::Path clip;
    clip.addRoundedRectangle (keys, corner);
    g.reduceClipRegion (clip);

    g.setColour (juce::Colour (0xffe9eaee));
    g.fillRect (keys);
    for (int n = 0; n < 128; ++n)
    {
        const float x0 = xForNote ((float) n), x1 = xForNote ((float) n + 1.0f);
        if (isBlackKey (n))
        {
            g.setColour (juce::Colour (0xff2a2b30));
            g.fillRect (juce::Rectangle<float> (x0, keys.getY(), x1 - x0, keys.getHeight() * 0.62f));
        }
        if (n % 12 == 0)
        {
            g.setColour (juce::Colour (0xff8d9098));
            g.fillRect (juce::Rectangle<float> (x0, keys.getY(), 0.8f, keys.getHeight()));
        }
    }

    // Shade the keys it doesn't listen to.
    const int lo = midiIn.lowNote.load(), hi = midiIn.highNote.load();
    const float loX = xForNote ((float) juce::jmin (lo, hi)), hiX = xForNote ((float) juce::jmax (lo, hi) + 1.0f);
    g.setColour (c.nodeBody.withAlpha (0.78f));
    g.fillRect (keys.withRight (loX));
    g.fillRect (keys.withLeft (hiX));

    // Keys being played: a lit bar on each, wider than the key itself (the
    // whole keyboard fits in the node, so one key is barely a pixel) --
    // MIDI colour inside the range it listens to, grey outside it.
    for (int n = 0; n < 128; ++n)
    {
        if (! shownKeys[(size_t) n])
            continue;

        const float x0 = xForNote ((float) n), x1 = xForNote ((float) n + 1.0f);
        const float w = juce::jmax (x1 - x0, 3.0f);
        const auto bar = juce::Rectangle<float> ((x0 + x1) * 0.5f - w * 0.5f, keys.getY(), w, keys.getHeight());
        const bool listened = n >= juce::jmin (lo, hi) && n <= juce::jmax (lo, hi);
        const auto colour = listened ? c.portMidi : c.textSecondary;

        g.setColour (colour.withAlpha (0.35f));
        g.fillRect (bar.expanded (2.0f, 0.0f));
        g.setColour (colour);
        g.fillRect (bar);
    }
    g.restoreState();

    // The two handles, with a tab above each to grab.
    for (const float x : { loX, hiX })
    {
        g.setColour (c.portMidi);
        g.fillRoundedRectangle (juce::Rectangle<float> (x - 1.5f, keys.getY() - 2.0f, 3.0f, keys.getHeight() + 4.0f), 1.5f);
        g.fillRoundedRectangle (juce::Rectangle<float> (x - 4.0f, 0.0f, 8.0f, 5.0f), 2.0f);
    }

    g.setColour (c.fieldBorder);
    g.drawRoundedRectangle (keys, corner, 1.0f);
}

void MidiRangeStrip::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (handleNear (e.position.x) >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void MidiRangeStrip::mouseDown (const juce::MouseEvent& e)
{
    dragging = handleNear (e.position.x);
    if (dragging < 0)
    {
        // Pressing elsewhere moves whichever end is nearer to there.
        const int note = noteAt (e.position.x);
        dragging = std::abs (note - midiIn.lowNote.load()) <= std::abs (note - midiIn.highNote.load()) ? 0 : 1;
    }
    mouseDrag (e);
}

void MidiRangeStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0)
        return;

    const int note = noteAt (e.position.x);
    if (dragging == 0)
        midiIn.lowNote = juce::jmin (note, midiIn.highNote.load());
    else
        midiIn.highNote = juce::jmax (note, midiIn.lowNote.load());

    repaint();
    if (onChange)
        onChange();
}

void MidiRangeStrip::mouseUp (const juce::MouseEvent&)
{
    dragging = -1;
}

void MidiRangeStrip::mouseDoubleClick (const juce::MouseEvent&)
{
    midiIn.lowNote = 0;
    midiIn.highNote = 127;
    repaint();
    if (onChange)
        onChange();
}

// -- MidiInNodeComponent ---------------------------------------------------------------

MidiInNodeComponent::MidiInNodeComponent (gallium::MidiInNode& midiInNode)
    : NodeComponent (midiInNode), midiIn (midiInNode), rangeStrip (midiInNode)
{
    nodeWidth = 220;

    channelBox.addItem ("All channels", 1);
    for (int ch = 1; ch <= 16; ++ch)
        channelBox.addItem ("Channel " + juce::String (ch), ch + 1);
    channelBox.setSelectedId (midiIn.channel.load() + 1, juce::dontSendNotification);
    channelBox.onChange = [this] { midiIn.channel = channelBox.getSelectedId() - 1; };
    channelBox.setTooltip ("Which MIDI channel it listens to");
    addAndMakeVisible (channelBox);

    pedalToggle.setToggleState (midiIn.sustainPedal.load(), juce::dontSendNotification);
    pedalToggle.onClick = [this] { midiIn.sustainPedal = pedalToggle.getToggleState(); };
    pedalToggle.setTooltip ("Notes keep sounding while the sustain pedal is down");
    addAndMakeVisible (pedalToggle);

    for (auto* label : { &rangeCaption, &ccCaption })
    {
        label->getProperties().set ("skinColour", "textDim");
        label->setFont (juce::Font (9.5f));
        label->setBorderSize ({});
        addAndMakeVisible (*label);
    }
    rangeCaption.setText ("NOTES", juce::dontSendNotification);
    ccCaption.setText ("CC", juce::dontSendNotification);
    ccCaption.setJustificationType (juce::Justification::centredRight);

    rangeLabel.setFont (juce::Font (10.5f));
    rangeLabel.setJustificationType (juce::Justification::centredRight);
    rangeLabel.setBorderSize ({});
    rangeLabel.setColour (juce::Label::textColourId, gallium::skin::get().colours.portMidi.interpolatedWith (juce::Colours::white, 0.35f));
    addAndMakeVisible (rangeLabel);
    updateRangeLabel();

    rangeStrip.onChange = [this] { updateRangeLabel(); };
    addAndMakeVisible (rangeStrip);

    learnButton.setTooltip ("Play the lowest key, then the highest, to set the range");
    learnButton.onClick = [this]
    {
        learnStage = learnStage == 0 ? 1 : 0;
        learnSeenCount = midiIn.incomingNoteCount.load();
        learnButton.setButtonText (learnStage == 0 ? "Learn" : "Lowest...");
        learnButton.setToggleState (learnStage != 0, juce::dontSendNotification);
    };
    addAndMakeVisible (learnButton);

    transposeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    transposeSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 62, 20);
    setSliderCaption (transposeSlider, "Transpose");
    transposeSlider.setRange ((double) gallium::MidiInNode::minTranspose, (double) gallium::MidiInNode::maxTranspose, 1.0);
    transposeSlider.textFromValueFunction = [] (double v)
    {
        const int st = juce::roundToInt (v);
        return (st > 0 ? "+" : "") + juce::String (st) + " st";
    };
    transposeSlider.valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("0123456789-").getDoubleValue(); };
    transposeSlider.setValue (midiIn.transpose.load(), juce::dontSendNotification);
    transposeSlider.setDoubleClickReturnValue (true, 0.0);
    transposeSlider.onValueChange = [this] { midiIn.transpose = juce::roundToInt (transposeSlider.getValue()); };
    transposeSlider.setTooltip ("Shifts every note by this many semitones (12 = an octave)");
    addAndMakeVisible (transposeSlider);

    valuesToggle.setToggleState (midiIn.showValues, juce::dontSendNotification);
    valuesToggle.onClick = [this]
    {
        midiIn.showValues = valuesToggle.getToggleState();
        updateSize();
        if (auto* parent = getParentComponent())
            parent->repaint(); // cables move with the outputs
    };
    addAndMakeVisible (valuesToggle);

    ccBox.setSliderStyle (juce::Slider::IncDecButtons);
    ccBox.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 34, 20);
    ccBox.setRange (0.0, 127.0, 1.0);
    ccBox.setValue (midiIn.ccNumber.load(), juce::dontSendNotification);
    ccBox.onValueChange = [this] { midiIn.ccNumber = (int) ccBox.getValue(); };
    ccBox.setTooltip ("Which controller the CC output follows (74 is often a synth's brightness or cutoff)");
    addChildComponent (ccBox);
    addChildComponent (ccCaption);

    lastValuesShown = getVisibleOutputCount() > 1;
    updateValuesToggle();
    watch.startTimerHz (10);
    updateSize();
}

int MidiInNodeComponent::getVisibleOutputCount() const
{
    return (midiIn.showValues || ! wiredOutputs.empty()) ? (int) midiIn.outputs.size() : 1;
}

void MidiInNodeComponent::updateValuesToggle()
{
    // Which value outputs (all but the first, MIDI) feed something? The
    // graph keeps connections in the inputs, so look at every input.
    std::set<size_t> wired;
    if (auto* canvas = dynamic_cast<NodeGraphCanvas*> (getParentComponent()))
        for (auto& n : canvas->getGraph().getNodes())
            for (auto& in : n->inputs)
                if (in->mode.load() == gallium::InputSourceMode::connection && in->sourceNode.load() == &midiIn)
                {
                    const int idx = in->sourceOutputIndex.load();
                    if (idx > 0)
                        wired.insert ((size_t) idx);
                }
    wiredOutputs = std::move (wired);

    // While a value is wired, its output can't be hidden.
    const bool locked = ! wiredOutputs.empty();
    valuesToggle.setEnabled (! locked);
    valuesToggle.setToggleState (midiIn.showValues || locked, juce::dontSendNotification);
    valuesToggle.setTooltip (locked ? "Shown while a value is wired to something"
                                    : "Show Pitch, Gate, Velocity and the rest as outputs, to wire into anything");

    const bool shown = getVisibleOutputCount() > 1;
    if (shown != lastValuesShown)
    {
        lastValuesShown = shown;
        updateSize();
        if (auto* parent = getParentComponent())
            parent->repaint();
    }
}

void MidiInNodeComponent::updateRangeLabel()
{
    const int lo = midiIn.lowNote.load(), hi = midiIn.highNote.load();
    rangeLabel.setText (lo == 0 && hi == 127 ? "All keys" : noteName (lo) + " - " + noteName (hi), juce::dontSendNotification);
}

void MidiInNodeComponent::learnTick()
{
    if (learnStage == 0)
        return;

    const int count = midiIn.incomingNoteCount.load();
    if (count == learnSeenCount)
        return;
    learnSeenCount = count;

    const int note = midiIn.lastIncomingNote.load();
    if (note < 0)
        return;

    if (learnStage == 1)
    {
        learnFirstNote = note;
        midiIn.lowNote = note;
        midiIn.highNote = note;
        learnStage = 2;
        learnButton.setButtonText ("Highest...");
    }
    else
    {
        midiIn.lowNote = juce::jmin (learnFirstNote, note);
        midiIn.highNote = juce::jmax (learnFirstNote, note);
        learnStage = 0;
        learnButton.setButtonText ("Learn");
        learnButton.setToggleState (false, juce::dontSendNotification);
    }
    updateRangeLabel();
    rangeStrip.repaint();
}

int MidiInNodeComponent::getExtraContentHeight() const
{
    return 8 + 22 + 6                    // channel, sustain pedal
         + 14 + 26 + 6                   // notes caption + strip
         + sliderRowHeight + 6           // transpose
         + 20 + 6;                       // show values (+ CC)
}

void MidiInNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 6);
    area.removeFromTop (2);

    auto channelRow = area.removeFromTop (22);
    pedalToggle.setBounds (channelRow.removeFromRight (98));
    channelRow.removeFromRight (4);
    channelBox.setBounds (channelRow);
    area.removeFromTop (6);

    auto captionRow = area.removeFromTop (14);
    rangeCaption.setBounds (captionRow.removeFromLeft (60));
    rangeLabel.setBounds (captionRow);
    auto stripRow = area.removeFromTop (26);
    learnButton.setBounds (stripRow.removeFromRight (62).reduced (0, 2));
    stripRow.removeFromRight (6);
    rangeStrip.setBounds (stripRow);
    area.removeFromTop (6);

    transposeSlider.setBounds (area.removeFromTop (sliderRowHeight));
    area.removeFromTop (6);

    auto valuesRow = area.removeFromTop (20);
    const bool shown = getVisibleOutputCount() > 1;
    ccBox.setVisible (shown);
    ccCaption.setVisible (shown);
    if (shown)
    {
        ccBox.setBounds (valuesRow.removeFromRight (74));
        ccCaption.setBounds (valuesRow.removeFromRight (22));
    }
    valuesToggle.setBounds (valuesRow);
}

} // namespace gallium::editor
