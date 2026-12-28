#include "KeepPanel.h"
#include "NoteBox.h"
#include "Skin.h"
#include "ValueFormat.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace gallium::editor
{

using Range = juce::Range<juce::int64>;

namespace
{
    struct Length { const char* name; int seconds; };
    constexpr Length lengths[] = { { "30 seconds", 30 }, { "minute", 60 }, { "2 minutes", 120 }, { "5 minutes", 300 }, { "10 minutes", 600 },
                                   { "15 minutes", 900 }, { "30 minutes", 1800 }, { "hour", 3600 } };

    juce::String howLong (double seconds)
    {
        if (seconds < 60.0)
            return valueformat::number (seconds, seconds < 10.0 ? 2 : 1) + " s";
        const int s = juce::roundToInt (seconds);
        return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
    }

    juce::String howLongAgo (juce::RelativeTime ago)
    {
        const int s = juce::jmax (0, juce::roundToInt (ago.inSeconds()));
        if (s < 60)
            return juce::String (s) + " s ago";
        const int minutes = (s + 30) / 60;
        if (minutes < 60)
            return juce::String (minutes) + " min ago";
        return juce::String (minutes / 60) + " h " + juce::String (minutes % 60) + " min ago";
    }
}

// -- The waveform ----------------------------------------------------------------------

class KeepPanel::View : public juce::Component,
                        public juce::SettableTooltipClient
{
public:
    explicit View (KeepPanel& p) : panel (p) {}

    static constexpr int labelHeight = 18; // under it, for the notes

    /** Shows a take from its end, with its last note picked. */
    void show (std::shared_ptr<const Take> newTake)
    {
        take = std::move (newTake);
        openedAt = juce::Time::getCurrentTime();
        selection = {};
        hovered = -1;
        playhead = -1;

        const auto total = length();
        loudest = 0.1f;
        if (take != nullptr)
        {
            const auto all = take->peak ({ 0, total });
            loudest = juce::jmax (loudest, -all.getStart(), all.getEnd());

            // The last note, but not one that has only just begun.
            const auto& pieces = take->getPieces();
            for (size_t i = pieces.size(); i-- > 0 && selection.isEmpty();)
                if (i == 0 || pieces[i].range.getEnd() < total || pieces[i].range.getLength() > frames (0.3))
                    selection = pieces[i].range;
        }
        const auto firstShown = juce::jmin (total, frames (60.0));
        setShown ((double) (total - firstShown), (double) firstShown);
        panel.selectionChanged();
    }

    juce::int64 length() const { return take != nullptr ? take->getLength() : 0; }
    Range getSelection() const { return selection; }
    double getStart() const { return start; }
    double getShown() const { return shown; }

    /** What's in view, in frames. */
    void setShown (double newStart, double newShown)
    {
        const double total = (double) juce::jmax ((juce::int64) 1, length());
        shown = juce::jlimit (juce::jmin (total, (double) frames (0.5)), total, newShown);
        start = juce::jlimit (0.0, total - shown, newStart);
        columns.clear();
        repaint();
        panel.viewChanged();
    }

    /** Zooms, keeping what's at `x` there. */
    void zoom (double factor, float x)
    {
        const double at = start + shown * x / juce::jmax (1, getWidth());
        const double next = juce::jlimit ((double) juce::jmin (length(), frames (0.5)), (double) juce::jmax ((juce::int64) 1, length()), shown / factor);
        setShown (at - next * x / juce::jmax (1, getWidth()), next);
    }

    void select (Range newSelection)
    {
        if (newSelection == selection)
            return;
        selection = newSelection;
        repaint();
        panel.selectionChanged();
    }

    /** The note before or after the one that's picked. */
    void step (int by)
    {
        if (take == nullptr || take->getPieces().empty())
            return;
        const auto& pieces = take->getPieces();
        int now = (int) pieces.size() - 1;
        while (now > 0 && pieces[(size_t) now].range.getStart() > selection.getStart())
            --now;
        const auto& piece = pieces[(size_t) juce::jlimit (0, (int) pieces.size() - 1, now + by)];
        select (piece.range);
        if ((double) piece.range.getStart() < start || (double) piece.range.getEnd() > start + shown)
            setShown ((double) piece.range.getStart() + (double) piece.range.getLength() * 0.5 - shown * 0.5, shown);
    }

    /** Where it's playing, or -1. */
    void setPlayhead (juce::int64 frame)
    {
        if (frame == playhead)
            return;
        for (const auto at : { playhead, frame })
            if (at >= 0)
                repaint ((int) xFor ((double) at) - 2, 0, 5, getHeight() - labelHeight);
        playhead = frame;
    }

    void resized() override { columns.clear(); }

    void paint (juce::Graphics& g) override
    {
        const auto& s = skin::get();
        const auto wave = waveArea();
        const float corner = juce::jmin (s.shape.fieldCorner, 6.0f);
        skin::drawDisplayBackground (g, wave, corner);

        if (length() <= 0)
        {
            g.setColour (s.colours.displayText);
            g.setFont (juce::Font (juce::FontOptions (13.0f)));
            g.drawText ("Nothing yet. Play something, then press Keep that again.", wave, juce::Justification::centred);
            skin::drawDisplayBorder (g, wave, corner);
            return;
        }

        makeColumns();
        const float left = xFor ((double) selection.getStart()), right = xFor ((double) selection.getEnd());
        if (! selection.isEmpty())
        {
            g.setColour (s.colours.traceAlt.withMultipliedAlpha (0.16f));
            g.fillRect (juce::Rectangle<float> (left, wave.getY(), juce::jmax (1.0f, right - left), wave.getHeight()).getIntersection (wave));
        }
        if (hovered >= 0)
        {
            const auto& piece = take->getPieces()[(size_t) hovered];
            g.setColour (s.colours.text.withMultipliedAlpha (0.05f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xFor ((double) piece.range.getStart()), wave.getY(), xFor ((double) piece.range.getEnd()), wave.getBottom())
                            .getIntersection (wave));
        }

        // Where silence was left out.
        const auto clip = g.getClipBounds().toFloat();
        g.setColour (s.colours.displayText.withMultipliedAlpha (0.45f));
        for (const auto& gap : take->getGaps())
            if (const float x = xFor ((double) gap.at); x > 0.0f && x < wave.getRight())
            {
                const float dashes[] = { 3.0f, 3.0f };
                g.drawDashedLine ({ x, wave.getY() + 1.0f, x, wave.getBottom() - 1.0f }, dashes, 2, 1.0f);
            }

        // The sound: a bar for every pixel.
        const float middle = wave.getCentreY(), half = (wave.getHeight() * 0.5f - 10.0f) / loudest;
        juce::RectangleList<float> plain, picked;
        for (int x = juce::jmax (0, (int) clip.getX()); x < juce::jmin ((int) columns.size(), (int) clip.getRight() + 1); ++x)
        {
            const auto column = columns[(size_t) x];
            const float top = middle - column.getEnd() * half, bottom = middle - column.getStart() * half;
            const auto bar = juce::Rectangle<float> ((float) x, juce::jmin (top, middle - 0.5f), 1.0f, juce::jmax (1.0f, bottom - top));
            ((float) x + 0.5f >= left && (float) x + 0.5f < right ? picked : plain).addWithoutMerging (bar);
        }
        g.setColour (s.colours.trace);
        g.fillRectList (plain);
        g.setColour (s.colours.traceAlt);
        g.fillRectList (picked);

        // The ends of what's picked, to drag.
        if (! selection.isEmpty())
            for (const auto& [x, edge] : { std::pair<float, Edge> (left, Edge::start), std::pair<float, Edge> (right, Edge::end) })
                if (x >= -1.0f && x <= wave.getRight() + 1.0f)
                {
                    const bool lit = edge == (dragging != Edge::none ? dragging : overEdge);
                    g.fillRect (juce::Rectangle<float> (juce::jlimit (0.0f, wave.getRight() - 1.0f, x - (lit ? 1.0f : 0.5f)), wave.getY(), lit ? 2.0f : 1.0f, wave.getHeight()));
                }

        if (length() > frames (60.0))
            drawTimes (g, wave);
        drawNotes (g, wave, left, right);

        if (playhead >= 0)
        {
            g.setColour (s.colours.playhead);
            g.fillRect (juce::Rectangle<float> (xFor ((double) playhead) - 0.75f, wave.getY(), 1.5f, wave.getHeight()));
        }
        skin::drawDisplayBorder (g, wave, corner);
    }

    // -- The mouse --

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto edge = edgeAt (e.position.x);
        setMouseCursor (edge != Edge::none ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        const int piece = edge != Edge::none ? -1 : pieceAt (e.position.x);
        if (piece != hovered || edge != overEdge)
        {
            hovered = piece;
            overEdge = edge;
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hovered = -1;
        overEdge = Edge::none;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragged = false;
        dragging = edgeAt (e.position.x);
        anchor = dragging == Edge::start ? selection.getEnd() : dragging == Edge::end ? selection.getStart()
               : e.mods.isShiftDown() && ! selection.isEmpty() ? selection.getStart()
               : snapped (e.position.x);
        beginDragAutoRepeat (30);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragged && std::abs (e.getDistanceFromDragStartX()) < 4)
            return;
        dragged = true;
        hovered = -1;

        // Past the end of what's shown: on to the rest of it.
        const float over = e.position.x < 0.0f ? e.position.x : juce::jmax (0.0f, e.position.x - (float) getWidth());
        if (! juce::exactlyEqual (over, 0.0f))
            setShown (start + shown * juce::jlimit (-0.05, 0.05, (double) over / getWidth()), shown);

        const auto at = snapped (e.position.x);
        Range range (juce::jmin (anchor, at), juce::jmax (anchor, at));
        if (dragging == Edge::none && take != nullptr)
        {
            // Across several notes: all of each. (Its ends can be moved from there.)
            int across = 0;
            auto whole = range;
            for (const auto& piece : take->getPieces())
                if (! piece.range.getIntersectionWith (range).isEmpty())
                {
                    whole = whole.getUnionWith (piece.range);
                    ++across;
                }
            if (across > 1)
                range = whole;
        }
        select (range);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! std::exchange (dragged, false) && dragging == Edge::none)
            if (const int piece = pieceAt (e.position.x); piece >= 0)
            {
                const auto range = take->getPieces()[(size_t) piece].range;
                select (e.mods.isShiftDown() && ! selection.isEmpty() ? selection.getUnionWith (range) : range);
            }
        dragging = Edge::none;
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (pieceAt (e.position.x) >= 0)
            panel.playOrStop();
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        const float by = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        if (e.mods.isCommandDown() || e.mods.isCtrlDown())
            zoom (std::pow (2.0, (double) wheel.deltaY * 2.0), e.position.x);
        else
            setShown (start - (double) (wheel.isReversed ? -by : by) * shown * 0.5, shown);
    }

    void mouseMagnify (const juce::MouseEvent& e, float factor) override { zoom (factor, e.position.x); }

private:
    enum class Edge { none, start, end };

    juce::int64 frames (double seconds) const { return (juce::int64) (seconds * (take != nullptr ? take->getSampleRate() : 48000.0)); }
    juce::Rectangle<float> waveArea() const { return getLocalBounds().withTrimmedBottom (labelHeight).toFloat(); }
    float xFor (double frame) const { return (float) ((frame - start) / shown * getWidth()); }

    juce::int64 frameAt (float x) const
    {
        return juce::jlimit ((juce::int64) 0, length(), (juce::int64) std::llround (start + shown * x / juce::jmax (1, getWidth())));
    }

    /** The frame at x, or the end of a note close to it. */
    juce::int64 snapped (float x) const
    {
        auto best = frameAt (x);
        float nearest = 6.0f;
        if (take != nullptr)
            for (const auto& piece : take->getPieces())
                for (const auto at : { piece.range.getStart(), piece.range.getEnd() })
                    if (const float away = std::abs (xFor ((double) at) - x); away < nearest)
                    {
                        nearest = away;
                        best = at;
                    }
        return best;
    }

    int pieceAt (float x) const
    {
        const auto at = frameAt (x);
        if (take != nullptr)
            for (size_t i = 0; i < take->getPieces().size(); ++i)
                if (take->getPieces()[i].range.contains (at))
                    return (int) i;
        return -1;
    }

    Edge edgeAt (float x) const
    {
        if (selection.isEmpty())
            return Edge::none;
        const float toStart = std::abs (xFor ((double) selection.getStart()) - x), toEnd = std::abs (xFor ((double) selection.getEnd()) - x);
        if (juce::jmin (toStart, toEnd) > 4.0f)
            return Edge::none;
        return toStart < toEnd ? Edge::start : Edge::end;
    }

    void makeColumns()
    {
        const int width = getWidth();
        if ((int) columns.size() == width || width <= 0)
            return;
        columns.assign ((size_t) width, {});

        // Close up, from the sound itself; the peaks will do otherwise.
        const double each = shown / width;
        juce::AudioBuffer<float> sound;
        const auto first = (juce::int64) start;
        if (each < 256.0)
        {
            sound.setSize (2, (int) shown + 2);
            take->read (first, sound.getNumSamples(), sound.getWritePointer (0), sound.getWritePointer (1));
        }

        for (int x = 0; x < width; ++x)
        {
            const auto from = (juce::int64) (start + x * each), to = juce::jmax (from + 1, (juce::int64) (start + (x + 1) * each));
            if (sound.getNumSamples() == 0)
            {
                columns[(size_t) x] = take->peak ({ from, to });
                continue;
            }
            const int at = (int) (from - first), n = juce::jmin ((int) (to - from), sound.getNumSamples() - at);
            const auto l = sound.findMinMax (0, at, n), r = sound.findMinMax (1, at, n);
            columns[(size_t) x] = { juce::jmin (l.getStart(), r.getStart()), juce::jmax (l.getEnd(), r.getEnd()) };
        }
    }

    /** How long ago it was, along the top. */
    void drawTimes (juce::Graphics& g, juce::Rectangle<float> wave) const
    {
        const auto& s = skin::get();
        g.setFont (juce::Font (juce::FontOptions (10.5f)));
        g.setColour (s.colours.displayText);
        const int count = juce::jmax (1, getWidth() / 170);
        for (int i = 0; i < count; ++i)
        {
            const float x = wave.getWidth() * (float) i / (float) count;
            g.fillRect (juce::Rectangle<float> (x, wave.getY(), 1.0f, 5.0f));
            g.drawText (howLongAgo (openedAt - take->timeAt (frameAt (x))), juce::Rectangle<float> (x + 5.0f, wave.getY() + 1.0f, 150.0f, 12.0f), juce::Justification::centredLeft);
        }
    }

    /** The keys that were played, under the notes they began. */
    void drawNotes (juce::Graphics& g, juce::Rectangle<float> wave, float left, float right) const
    {
        const auto& s = skin::get();
        const juce::Font font (juce::FontOptions (11.0f));
        g.setFont (font);
        float free = -1.0e6f, lastTick = -1.0e6f; // the end of the last one written, and the last tick
        const auto& pieces = take->getPieces();
        const auto picked = std::find_if (pieces.begin(), pieces.end(), [this] (const auto& p) { return ! p.keys.empty() && selection.contains (p.range.getStart()); });
        const float pickedAt = picked != pieces.end() ? xFor ((double) picked->range.getStart()) : 1.0e6f; // its name comes first
        for (const auto& piece : pieces)
        {
            const float x = xFor ((double) piece.range.getStart());
            if (x > wave.getRight())
                break;
            if (piece.keys.empty() || xFor ((double) piece.range.getEnd()) < 0.0f)
                continue;

            const bool isPicked = x >= left - 0.5f && x < right - 0.5f;
            g.setColour (isPicked ? s.colours.text : s.colours.textDim);
            if (x >= 0.0f && x - lastTick >= 5.0f)
            {
                g.fillRect (juce::Rectangle<float> (x, wave.getBottom(), 1.0f, 5.0f));
                lastTick = x;
            }

            juce::StringArray names;
            for (const int key : piece.keys)
                names.add (noteName (key));
            const auto text = names.joinIntoString (" ");
            const float width = juce::GlyphArrangement::getStringWidth (font, text);
            const float at = juce::jmax (0.0f, x) + 3.0f;
            if (at < free || at + width > wave.getRight() || (! isPicked && at < pickedAt && at + width > pickedAt))
                continue;
            g.drawText (text, juce::Rectangle<float> (at, wave.getBottom() + 3.0f, width + 2.0f, (float) labelHeight - 4.0f), juce::Justification::centredLeft, false);
            free = at + width + 6.0f;
        }
    }

    KeepPanel& panel;
    std::shared_ptr<const Take> take;
    juce::Time openedAt;

    double start = 0.0, shown = 1.0;           // what's in view, in frames
    float loudest = 1.0f;
    std::vector<juce::Range<float>> columns;   // the lowest and highest in each pixel; empty when they need working out

    Range selection;
    juce::int64 anchor = 0, playhead = -1;
    int hovered = -1;
    Edge overEdge = Edge::none, dragging = Edge::none;
    bool dragged = false;
};

// -- The card ------------------------------------------------------------------------------

KeepPanel::KeepPanel()
{
    setWantsKeyboardFocus (true);

    titleLabel.setText ("The last", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
    titleLabel.setBorderSize ({ 0, 0, 0, 0 });
    addAndMakeVisible (titleLabel);

    for (const auto& l : lengths)
        lengthBox.addItem (l.name, l.seconds);
    lengthBox.setTooltip ("How much every Gallium remembers from here on, silence left out. Up to 2 minutes stays in memory; "
                          "longer goes in a temporary file for each (an hour is about 1.4 GB) that's deleted when the project closes");
    lengthBox.onChange = [this]
    {
        const int seconds = lengthBox.getSelectedId();
        if (seconds <= 0)
            return;
        settings->update ([seconds] (auto& s) { s.keepSeconds = seconds; }); // (which is where every Gallium gets it from)
        showHint (true);
    };
    addAndMakeVisible (lengthBox);

    // The keys stay the panel's, whatever's clicked.
    for (auto* c : std::initializer_list<juce::Component*> { &lengthBox, &zoomOutButton, &zoomInButton, &closeButton, &playButton, &dragOutButton, &samplerButton })
        c->setWantsKeyboardFocus (false);

    for (auto* label : { &hintLabel, &pickedLabel })
    {
        label->setFont (juce::Font (juce::FontOptions (12.5f)));
        label->getProperties().set ("skinColour", "textDim");
        label->setMinimumHorizontalScale (0.85f);
        addAndMakeVisible (*label);
    }

    const std::tuple<juce::TextButton*, const char*, const char*> icons[] = {
        { &zoomOutButton, "minus", "Show more of it" }, { &zoomInButton, "new", "Look closer. Ctrl+scroll does too" }, { &closeButton, "close", "Close" } };
    for (const auto& [button, icon, tip] : icons)
    {
        button->getProperties().set ("skinRole", "toolbar");
        button->getProperties().set ("icon", icon);
        button->setTooltip (tip);
        addAndMakeVisible (*button);
    }
    zoomOutButton.onClick = [this] { view->zoom (0.5, (float) view->getWidth() * 0.5f); };
    zoomInButton.onClick = [this] { view->zoom (2.0, (float) view->getWidth() * 0.5f); };
    closeButton.onClick = [this] { close(); };

    view = std::make_unique<View> (*this);
    addAndMakeVisible (*view);

    scrollBar.setAutoHide (false);
    scrollBar.addListener (this);
    addChildComponent (scrollBar);

    playButton.setTooltip ("Hear what's picked. Double-clicking a note plays it too");
    playButton.onClick = [this] { playOrStop(); };
    addAndMakeVisible (playButton);

    dragOutButton.setTooltip ("Drag this into your DAW, or a folder. Or click to save it");
    dragOutButton.getName = [this]
    {
        const int key = take != nullptr ? take->keyFor (view->getSelection()) : -1;
        const auto name = getName != nullptr ? getName() : juce::String ("Gallium");
        return key >= 0 ? name + " " + noteName (key) : name;
    };
    dragOutButton.writeTo = [this] (const juce::File& file)
    {
        if (take == nullptr)
            return false;
        juce::MouseCursor::showWaitCursor(); // an hour of it takes a moment
        const bool written = take->writeWav (view->getSelection(), file);
        juce::MouseCursor::hideWaitCursor();
        return written;
    };
    addAndMakeVisible (dragOutButton);

    samplerButton.getProperties().set ("skinRole", "primary");
    samplerButton.onClick = [this] { makeSampler(); };
    addAndMakeVisible (samplerButton);
}

KeepPanel::~KeepPanel()
{
    stopTimer();
    if (player != nullptr)
        player->stop();
}

void KeepPanel::connect (gallium::HeardLately& heardLately, gallium::TakePlayer& takePlayer)
{
    heard = &heardLately;
    player = &takePlayer;
}

void KeepPanel::open()
{
    if (heard == nullptr)
        return;

    lengthBox.setSelectedId (settings->get().keepSeconds, juce::dontSendNotification);
    player->stop();
    take = heard->take();
    view->show (take);
    showHint (false);
    setVisible (true);
    toFront (true);
}

void KeepPanel::close()
{
    if (player != nullptr)
        player->stop();
    stopTimer();
    setVisible (false);
    take = nullptr; // it can be big
    view->show (nullptr);
}

void KeepPanel::showHint (bool lengthChanged)
{
    juce::String text;
    if (take != nullptr && take->getLength() > 0)
    {
        const auto& pieces = take->getPieces();
        const bool anyNotes = std::any_of (pieces.begin(), pieces.end(), [] (const auto& p) { return ! p.keys.empty(); });
        text = anyNotes ? "Click a note to pick it, or drag across several." : "Drag across the part you want.";
    }

    if (lengthChanged)
    {
        text = "From now on.";
        const int seconds = settings->get().keepSeconds;
        if (seconds > gallium::HeardLately::inMemory && take != nullptr)
        {
            const double megabytes = seconds * take->getSampleRate() * 8.0e-6;
            text += " It's kept in a temporary file, up to " + (megabytes < 1000.0 ? juce::String (juce::roundToInt (megabytes / 10.0) * 10) + " MB" : juce::String (megabytes / 1000.0, 1) + " GB")
                  + ", while the project is open.";
        }
    }
    else if (heard->isOutOfDisk())
        text = "There's no room on the disk for that much, so less is kept.";
    hintLabel.setText (text, juce::dontSendNotification);
}

void KeepPanel::selectionChanged()
{
    const auto picked = view->getSelection();
    const double seconds = take != nullptr ? (double) picked.getLength() / take->getSampleRate() : 0.0;
    const bool any = take != nullptr && ! picked.isEmpty();

    playButton.setEnabled (any);
    dragOutButton.setEnabled (any);
    samplerButton.setEnabled (any && seconds <= longestSample);
    samplerButton.setTooltip (seconds > longestSample ? "A Sampler can take a minute of it at most. Pick less, or drag it out as a WAV"
                                                      : "Adds a Sampler that plays it, already set to the right key");
    if (! any)
    {
        pickedLabel.setText ({}, juce::dontSendNotification);
        return;
    }

    const int key = take->keyFor (picked);
    pickedLabel.setText ((key >= 0 ? noteName (key) + ", " : juce::String()) + howLong (seconds), juce::dontSendNotification);
}

void KeepPanel::viewChanged()
{
    const auto total = (double) view->length();
    const bool all = view->getShown() >= total - 1.0;
    zoomOutButton.setEnabled (! all);
    zoomInButton.setEnabled (total > 0.0);
    scrollBar.setVisible (! all);
    scrollBar.setRangeLimits (0.0, juce::jmax (1.0, total), juce::dontSendNotification);
    scrollBar.setCurrentRange (view->getStart(), view->getShown(), juce::dontSendNotification);
}

void KeepPanel::scrollBarMoved (juce::ScrollBar*, double newStart)
{
    view->setShown (newStart, view->getShown());
}

void KeepPanel::playOrStop()
{
    if (player == nullptr || take == nullptr)
        return;
    if (player->getPosition() >= 0)
    {
        player->stop();
        timerCallback();
        return;
    }
    if (view->getSelection().isEmpty())
        return;
    player->play (take, view->getSelection());
    playButton.setButtonText ("Stop");
    startTimerHz (40);
}

void KeepPanel::timerCallback()
{
    const auto at = player->getPosition();
    view->setPlayhead (at);
    if (at < 0)
    {
        playButton.setButtonText ("Play");
        stopTimer();
    }
}

void KeepPanel::makeSampler()
{
    if (take == nullptr)
        return;
    const auto picked = view->getSelection();
    const auto sound = take->getSound (picked);
    const int key = take->keyFor (picked);
    if (sound == nullptr || onMakeSampler == nullptr)
        return;
    close();
    onMakeSampler (sound, key >= 0 ? key : gallium::SamplerNode::midiRootNote);
}

juce::Rectangle<int> KeepPanel::card() const
{
    return getLocalBounds().withTrimmedLeft (shadow).withTrimmedRight (shadow).withTrimmedBottom (shadow);
}

void KeepPanel::resized()
{
    auto area = card().reduced (16, 12);

    auto header = area.removeFromTop (26);
    closeButton.setBounds (header.removeFromRight (28));
    header.removeFromRight (8);
    zoomInButton.setBounds (header.removeFromRight (28));
    zoomOutButton.setBounds (header.removeFromRight (28));
    header.removeFromRight (8);
    titleLabel.setBounds (header.removeFromLeft (62));
    lengthBox.setBounds (header.removeFromLeft (112).withSizeKeepingCentre (112, 24));
    header.removeFromLeft (10);
    hintLabel.setBounds (header);
    area.removeFromTop (8);

    auto footer = area.removeFromBottom (28);
    playButton.setBounds (footer.removeFromLeft (76));
    samplerButton.setBounds (footer.removeFromRight (134));
    footer.removeFromRight (8);
    dragOutButton.setBounds (footer.removeFromRight (134));
    footer.removeFromLeft (8);
    pickedLabel.setBounds (footer);
    area.removeFromBottom (8);

    scrollBar.setBounds (area.removeFromBottom (10));
    area.removeFromBottom (2);
    view->setBounds (area);
}

void KeepPanel::paint (juce::Graphics& g)
{
    const auto& s = skin::get();
    const auto area = card().toFloat();
    const float corner = juce::jmax (s.shape.controlCorner, s.shape.nodeCorner);
    skin::drawShadow (g, area, corner, (float) shadow, 1.5f);
    g.setColour (s.colours.dialog);
    g.fillRoundedRectangle (area, corner);
    g.setColour (s.colours.menuBorder);
    g.drawRoundedRectangle (area.reduced (0.5f), corner, 1.0f);
}

bool KeepPanel::hitTest (int x, int y)
{
    return card().contains (x, y); // not its shadow
}

bool KeepPanel::keyPressed (const juce::KeyPress& key)
{
    // (Not Space: that's for the DAW, to start and stop the song.)
    if (key == juce::KeyPress::escapeKey)
        close();
    else if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
        view->step (key == juce::KeyPress::leftKey ? -1 : 1);
    else if (key == juce::KeyPress::returnKey && samplerButton.isEnabled())
        makeSampler();
    else
        return false;
    return true;
}

} // namespace gallium::editor
