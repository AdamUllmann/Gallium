#include "MidiInNodeComponent.h"
#include "NodeComponent.h"

#include "GalliumLookAndFeel.h"
#include "NodeGraphCanvas.h"
#include "NoteBox.h"
#include "Skin.h"

namespace gallium::editor
{

namespace
{
    // Within an octave: the white key each is, or for a black one, the white key to its left.
    constexpr int whiteKeyOf[] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };

    bool isBlackKey (int note)
    {
        const int pc = note % 12;
        return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
    }
}

// -- MidiKeys ------------------------------------------------------------------------

MidiKeys::MidiKeys (gallium::MidiInNode& node) : midiIn (node)
{
    under.fill (-1);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    showRange();
    startTimerHz (30);
}

MidiKeys::~MidiKeys()
{
    stopTimer();
    if (! midiIn.keysStayDown)
        for (const int key : under)
            midiIn.release (key);
}

void MidiKeys::moveOctave (int by)
{
    midiIn.firstKeyShown = juce::jlimit (0, 108, firstKey() + 12 * by);
    repaint();
    if (onChange)
        onChange();
}

void MidiKeys::showRange()
{
    const int low = juce::jmin (midiIn.lowNote.load(), midiIn.highNote.load()), high = juce::jmax (midiIn.lowNote.load(), midiIn.highNote.load());
    const auto shownFrom = [low, high] (int first) { return juce::jmax (0, juce::jmin (high, first + numKeys - 1) - juce::jmax (low, first) + 1); };
    if (firstKey() >= 0 && shownFrom (firstKey()) > 0)
        return;

    // As many of them as there's room for, as near middle C as they come.
    constexpr int middle = 48;
    int best = middle;
    for (int first = 0; first <= 108; first += 12)
        if (shownFrom (first) > shownFrom (best) || (shownFrom (first) == shownFrom (best) && std::abs (first - middle) < std::abs (best - middle)))
            best = first;
    midiIn.firstKeyShown = best;
    repaint();
    if (onChange)
        onChange();
}

bool MidiKeys::isPlayedBeyond (int side) const
{
    for (int key = side < 0 ? 0 : firstKey() + numKeys; key < (side < 0 ? firstKey() : 128); ++key)
        if (isDown (key))
            return true;
    return false;
}

juce::Rectangle<float> MidiKeys::boundsOf (int key) const
{
    const auto area = getLocalBounds().toFloat().reduced (1.0f);
    const float width = area.getWidth() / (float) numWhiteKeys;
    const int at = key - firstKey();
    const float x = area.getX() + width * (float) (at / 12 * 7 + whiteKeyOf[at % 12]);
    if (isBlackKey (key))
        return { x + width * 0.69f, area.getY(), width * 0.62f, area.getHeight() * 0.6f };
    return { x, area.getY(), width, area.getHeight() };
}

int MidiKeys::keyAt (juce::Point<float> at) const
{
    for (const bool black : { true, false }) // the black ones are on top
        for (int key = firstKey(); key < juce::jmin (128, firstKey() + numKeys); ++key)
            if (isBlackKey (key) == black && boundsOf (key).contains (at))
                return key;
    return -1;
}

void MidiKeys::press (int finger, int key, juce::Point<float> at)
{
    auto& was = under[(size_t) finger];
    if (key == was)
        return;
    midiIn.release (was);
    was = key;
    if (key >= 0)
    {
        const auto area = boundsOf (key);
        midiIn.press (key, juce::jmap (juce::jlimit (0.0f, 1.0f, (at.y - area.getY()) / area.getHeight()), 0.35f, 1.0f));
    }
    timerCallback(); // straight away
}

void MidiKeys::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;
    const int finger = juce::jlimit (0, (int) under.size() - 1, e.source.getIndex()), key = keyAt (e.position);
    if (midiIn.keysStayDown && midiIn.isPressedByHand (key))
    {
        midiIn.release (key);
        timerCallback();
        return;
    }
    press (finger, key, e.position);
    if (midiIn.keysStayDown)
        under[(size_t) finger] = -1; // it's no finger that holds it
}

void MidiKeys::mouseDrag (const juce::MouseEvent& e)
{
    const int finger = juce::jlimit (0, (int) under.size() - 1, e.source.getIndex());
    if (under[(size_t) finger] < 0)
        return;
    // Off the end of the keys, or below them, it's still the nearest one.
    const auto area = getLocalBounds().toFloat().reduced (2.0f);
    if (const int key = keyAt (area.getConstrainedPoint (e.position)); key >= 0)
        press (finger, key, e.position);
}

void MidiKeys::mouseUp (const juce::MouseEvent& e)
{
    press (juce::jlimit (0, (int) under.size() - 1, e.source.getIndex()), -1, {});
}

void MidiKeys::timerCallback()
{
    if (NodeComponent::isHiddenInOverview (*this))
        return; // not drawn: see NodeComponent::isHiddenInOverview()

    std::bitset<128> now;
    for (int key = 0; key < 128; ++key)
        now.set ((size_t) key, isDown (key));
    if (now == shownDown)
        return;
    shownDown = now;
    repaint();
    if (onChange)
        onChange();
}

void MidiKeys::paint (juce::Graphics& g)
{
    const auto& skin = gallium::skin::get();
    const auto& c = skin.colours;
    const float corner = juce::jmin (2.5f, skin.shape.fieldCorner);
    const int low = juce::jmin (midiIn.lowNote.load(), midiIn.highNote.load()), high = juce::jmax (midiIn.lowNote.load(), midiIn.highNote.load());

    g.setColour (juce::Colour (0xff0e0e12));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), corner + 1.0f);

    g.setFont (juce::Font (juce::FontOptions (9.0f)));
    for (const bool black : { false, true })
        for (int key = firstKey(); key < firstKey() + numKeys; ++key)
        {
            if (isBlackKey (key) != black)
                continue;
            const auto area = boundsOf (key).reduced (black ? 0.0f : 0.5f, 0.0f);
            const bool isThere = key < 128, isListenedTo = isThere && key >= low && key <= high;
            const bool isLit = isThere && shownDown[(size_t) key];

            auto colour = juce::Colour (black ? 0xff1d1e23 : 0xffe9eaee);
            if (isLit)
                colour = isListenedTo ? (black ? c.portMidi.darker (0.25f) : c.portMidi) : c.textSecondary;
            else if (! isListenedTo)
                colour = colour.interpolatedWith (c.nodeBody, black ? 0.45f : isThere ? 0.72f : 0.92f);

            juce::Path shape; // square at the top, round at the bottom
            shape.addRoundedRectangle (area.getX(), area.getY(), area.getWidth(), area.getHeight(), corner, corner, false, false, true, true);
            g.setColour (colour);
            g.fillPath (shape);

            if (key % 12 == 0 && isThere)
            {
                g.setColour (isLit ? c.portMidi.darker (1.6f) : colour.contrasting (0.55f));
                g.drawFittedText (noteName (key), area.withTop (area.getBottom() - 13.0f).toNearestInt(), juce::Justification::centred, 1, 0.6f);
            }
        }
}

// -- MidiInNodeComponent ---------------------------------------------------------------

MidiInNodeComponent::MidiInNodeComponent (gallium::MidiInNode& midiInNode)
    : NodeComponent (midiInNode), midiIn (midiInNode)
{
    nodeWidth = 220;

    channelBox.addItem ("All channels", 1);
    for (int ch = 1; ch <= 16; ++ch)
        channelBox.addItem ("Channel " + juce::String (ch), ch + 1);
    channelBox.setSelectedId (midiIn.channel.load() + 1, juce::dontSendNotification);
    channelBox.onChange = [this] { midiIn.channel = channelBox.getSelectedId() - 1; };
    channelBox.setTooltip ("Which MIDI channel it listens to");
    addAndMakeVisible (channelBox);

    lowBox.setTooltip ("The lowest key it listens to. Click to type, or drag up and down");
    highBox.setTooltip ("The highest key it listens to. Click to type, or drag up and down");
    lowBox.onChange = [this] { midiIn.highNote = juce::jmax (midiIn.lowNote.load(), midiIn.highNote.load()); rangeChanged(); };
    highBox.onChange = [this] { midiIn.lowNote = juce::jmin (midiIn.lowNote.load(), midiIn.highNote.load()); rangeChanged(); };
    addAndMakeVisible (lowBox);
    addAndMakeVisible (highBox);

    learnButton.setTooltip ("Play the lowest key, then the highest, to set which ones it listens to");
    learnButton.onClick = [this]
    {
        learnStage = learnStage == 0 ? 1 : 0;
        learnSeenCount = midiIn.incomingNoteCount.load();
        learnButton.setButtonText (learnStage == 0 ? "Learn" : "Low...");
        learnButton.setToggleState (learnStage != 0, juce::dontSendNotification);
    };
    addAndMakeVisible (learnButton);

    keys.onChange = [this] { updateKeys(); };
    addAndMakeVisible (keys);
    octaveDown.getProperties().set ("icon", "previous");
    octaveUp.getProperties().set ("icon", "next");
    octaveDown.setTooltip ("An octave lower");
    octaveUp.setTooltip ("An octave higher");
    octaveDown.onClick = [this] { keys.moveOctave (-1); };
    octaveUp.onClick = [this] { keys.moveOctave (1); };
    addAndMakeVisible (octaveDown);
    addAndMakeVisible (octaveUp);
    updateKeys();

    holdToggle.setTooltip ("Keys you click stay down until you click them again, so you can turn knobs while they sound");
    holdToggle.setToggleState (midiIn.keysStayDown, juce::dontSendNotification);
    holdToggle.onClick = [this]
    {
        midiIn.keysStayDown = holdToggle.getToggleState();
        if (! midiIn.keysStayDown)
            midiIn.releaseAll();
    };
    addAndMakeVisible (holdToggle);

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
    addKnob (transposeSlider);

    valuesToggle.setToggleState (midiIn.showValues, juce::dontSendNotification);
    valuesToggle.onClick = [this]
    {
        midiIn.showValues = valuesToggle.getToggleState();
        updateSize();
        if (auto* parent = getParentComponent())
            parent->repaint(); // cables move with the outputs
    };
    addAndMakeVisible (valuesToggle);

    ccBox.setTooltip ("Which controller the CC output follows (74 is often a synth's brightness or cutoff). Click to type, or drag up and down");
    addChildComponent (ccBox);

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

void MidiInNodeComponent::rangeChanged()
{
    lowBox.showNumber();
    highBox.showNumber();
    keys.showRange();
    keys.repaint();
}

void MidiInNodeComponent::updateKeys()
{
    // An arrow lights up for keys that are down where they can't be seen.
    for (const int side : { -1, 1 })
    {
        auto& arrow = side < 0 ? octaveDown : octaveUp;
        arrow.setEnabled (side < 0 ? midiIn.firstKeyShown > 0 : midiIn.firstKeyShown < 108);
        arrow.getProperties().set ("textColour", keys.isPlayedBeyond (side) ? "portMidi" : "");
        arrow.repaint();
    }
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
        learnButton.setButtonText ("High...");
    }
    else
    {
        midiIn.lowNote = juce::jmin (learnFirstNote, note);
        midiIn.highNote = juce::jmax (learnFirstNote, note);
        learnStage = 0;
        learnButton.setButtonText ("Learn");
        learnButton.setToggleState (false, juce::dontSendNotification);
    }
    rangeChanged();
}

int MidiInNodeComponent::getExtraContentHeight() const
{
    return 2 + 2 * settingHeight // transpose, and which notes
         + 2 + keysHeight + 5
         + 20 + 6;               // Show values and Hold
}

void MidiInNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    // Beside the MIDI output.
    channelBox.setBounds (getOutputLine (0).withX (8).withWidth (140).withSizeKeepingCentre (140, 22));

    // And the last output's number beside that one's name.
    const int numOutputs = getVisibleOutputCount();
    ccBox.setVisible (numOutputs > 1);
    if (numOutputs > 1)
        ccBox.setBounds (getOutputLine (numOutputs - 1).withX (getWidth() - 40 - CountBox::width).withWidth (CountBox::width).withSizeKeepingCentre (CountBox::width, CountBox::height));

    area.removeFromTop (2);
    auto line = area.removeFromTop (settingHeight);
    nameLine (line, "Transpose");
    layoutSetting (transposeSlider, line);

    line = area.removeFromTop (settingHeight);
    nameLine (line, "Notes");
    lowBox.setBounds (line.withX (62).withWidth (36).withSizeKeepingCentre (36, CountBox::height));
    nameLine (line.withX (101).withWidth (14), "to");
    highBox.setBounds (line.withX (116).withWidth (36).withSizeKeepingCentre (36, CountBox::height));
    learnButton.setBounds (line.withX (getWidth() - 8 - 52).withWidth (52).withSizeKeepingCentre (52, 20));

    area.removeFromTop (2);
    auto row = area.removeFromTop (keysHeight).reduced (8, 0);
    octaveDown.setBounds (row.removeFromLeft (18));
    octaveUp.setBounds (row.removeFromRight (18));
    keys.setBounds (row.reduced (3, 0));
    area.removeFromTop (5);

    row = area.removeFromTop (20);
    valuesToggle.setBounds (row.withX (5).withWidth (110));
    holdToggle.setBounds (row.withX (126).withWidth (70));
}

} // namespace gallium::editor
