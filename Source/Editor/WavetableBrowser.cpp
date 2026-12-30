#include "WavetableBrowser.h"
#include "InfoHeader.h"
#include "Skin.h"
#include "WavetableView.h"
#include "../Graph/WavetableMaker.h"

#include <algorithm>

namespace gallium::editor
{

using gallium::OscillatorNode;
using gallium::Wavetable;
using gallium::wavetables::Entry;

namespace
{
    constexpr int rowHeight = 46, headingHeight = 26, sidebarWidth = 124;
    constexpr int pictureWidth = 68, pictureHeight = 36;

    juce::String keyOf (const Entry& e)
    {
        const auto r = e.getReference();
        return (r.inPack ? "pack:" : e.isBuiltIn() ? "built in:" : "yours:") + r.name;
    }

    juce::String keyOf (const OscillatorNode& osc)
    {
        const auto r = gallium::sounds::Reference::fromString (osc.getTableName(), osc.isTableInPack());
        return (r.inPack ? "pack:" : gallium::wavetables::isBuiltIn (r.name) ? "built in:" : "yours:") + r.name;
    }

    bool play (OscillatorNode& osc, const Entry& e)
    {
        if (e.isBuiltIn())
            osc.setTable (e.name, false);
        else if (! osc.loadTable (e.file))
            return false;
        osc.setWaveform (OscillatorNode::Waveform::wavetable);
        return true;
    }

    bool hasAll (const juce::String& text, const juce::StringArray& words)
    {
        return std::all_of (words.begin(), words.end(), [lower = text.toLowerCase()] (const juce::String& w) { return lower.contains (w); });
    }
}

//==============================================================================
class WavetableBrowser::Sidebar : public juce::Component
{
public:
    explicit Sidebar (WavetableBrowser& b) : browser (b)
    {
        for (const auto& s : b.sections)
            numOwn += s.isPack ? 0 : 1;
    }

    juce::Rectangle<int> boundsOf (int index) const { return { 0, index * 30 + (index >= numOwn ? 24 : 0), getWidth(), 27 }; }
    int getFullHeight() const { return boundsOf ((int) browser.sections.size() - 1).getBottom(); }

    void paint (juce::Graphics& g) override
    {
        const auto& s = skin::get();
        const float corner = juce::jmin (s.shape.controlCorner, 7.0f);
        for (int i = 0; i < (int) browser.sections.size(); ++i)
        {
            const auto& part = browser.sections[(size_t) i];
            const auto r = boundsOf (i);
            const bool chosen = i == browser.section && ! browser.isSearching();
            if (chosen || i == hovered)
            {
                g.setColour (chosen ? s.colours.highlight : s.colours.menuHighlight.withMultipliedAlpha (0.6f));
                g.fillRoundedRectangle (r.toFloat(), corner);
            }
            auto text = r.reduced (9, 0);
            g.setFont (juce::Font (juce::FontOptions (11.5f)));
            g.setColour (s.colours.textDim);
            g.drawText (juce::String ((int) part.tables.size()), text.removeFromRight (24), juce::Justification::centredRight);
            g.setFont (juce::Font (juce::FontOptions (13.0f, chosen ? juce::Font::bold : juce::Font::plain)));
            g.setColour (chosen ? s.colours.text : s.colours.textSecondary);
            g.drawText (i == 1 ? "Yours" : part.name, text, juce::Justification::centredLeft, true);
        }
        if ((int) browser.sections.size() > numOwn)
        {
            g.setColour (s.colours.textDim);
            g.setFont (juce::Font (juce::FontOptions (11.5f)));
            g.drawText ("From packs", boundsOf (numOwn).translated (9, -22).withHeight (20), juce::Justification::centredLeft);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override { setHovered (at (e.getPosition())); }
    void mouseExit (const juce::MouseEvent&) override   { setHovered (-1); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (const int i = at (e.getPosition()); i >= 0)
            browser.selectSection (i);
    }

private:
    int at (juce::Point<int> p) const
    {
        for (int i = 0; i < (int) browser.sections.size(); ++i)
            if (boundsOf (i).contains (p))
                return i;
        return -1;
    }
    void setHovered (int i)
    {
        if (std::exchange (hovered, i) != i)
            repaint();
    }

    WavetableBrowser& browser;
    int numOwn = 0; // the sections that didn't come with a pack
    int hovered = -1;
};

//==============================================================================
class WavetableBrowser::List : public juce::Component
{
public:
    explicit List (WavetableBrowser& b) : browser (b) { addChildComponent (about); }

    struct Row
    {
        juce::Range<int> y;
        const Entry* entry = nullptr; // or a heading
        juce::String text;            // the heading, or a line about it
        juce::String key;
        WavetableCards::Ptr card;     // once it's been read
    };

    void update (const juce::StringArray& words)
    {
        rows.clear();
        int y = 0;
        const auto add = [&] (int height, const Entry* entry, const juce::String& text)
        {
            rows.push_back ({ { y, y + height }, entry, text, entry != nullptr ? keyOf (*entry) : juce::String(), nullptr });
            y += height;
        };
        auto& section = browser.sections[(size_t) browser.section];
        if (words.isEmpty() && ! section.isPack && section.author.isEmpty() && section.website.isEmpty())
        {
            const auto tags = gallium::wavetables::tagsOf (section);
            section.author = tags.author;
            section.website = tags.website;
        }
        about.setVisible (words.isEmpty() && (section.author + section.description + section.website).isNotEmpty());
        if (about.isVisible())
        {
            about.set (section.name + (section.author.isNotEmpty() ? " by " + section.author : juce::String()), section.description, section.website);
            about.setWidth (getWidth());
            y = about.getHeight();
        }
        if (words.isEmpty())
        {
            juce::String category;
            for (const auto& e : section.tables)
            {
                if (std::exchange (category, e.category) != e.category)
                    add (headingHeight, nullptr, e.category);
                add (rowHeight, &e, e.description);
            }
        }
        else
            for (const auto& part : browser.sections)
            {
                // Every word has to be somewhere. Those with them in the name come first.
                std::vector<const Entry*> found, others;
                for (const auto& e : part.tables)
                    if (hasAll (e.name, words))
                        found.push_back (&e);
                    else if (hasAll (e.name + " " + e.category + " " + e.description + " " + part.name, words))
                        others.push_back (&e);
                found.insert (found.end(), others.begin(), others.end());
                if (! found.empty())
                    add (headingHeight, nullptr, part.name);
                for (const auto* e : found)
                    add (rowHeight, e, e->description.isNotEmpty() ? e->description : e->category);
            }
        setSize (getWidth(), juce::jmax (1, y));
        repaint();
    }

    std::vector<Row>& getRows() noexcept { return rows; }

    void paint (juce::Graphics& g) override
    {
        const auto& s = skin::get();
        const auto* osc = browser.getOscillator();
        const auto playing = osc != nullptr && osc->getWaveform() == OscillatorNode::Waveform::wavetable ? keyOf (*osc) : juce::String();
        const float corner = juce::jmin (s.shape.controlCorner, 7.0f);
        const auto clip = g.getClipBounds();

        for (int i = 0; i < (int) rows.size(); ++i)
        {
            const auto& row = rows[(size_t) i];
            const juce::Rectangle<int> r (0, row.y.getStart(), getWidth(), row.y.getLength());
            if (! r.intersects (clip))
                continue;
            if (row.entry == nullptr)
            {
                g.setColour (s.colours.textDim);
                g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
                g.drawText (row.text, r.reduced (8, 0).withTrimmedTop (6), juce::Justification::centredLeft, true);
                continue;
            }

            const bool isPlaying = row.key == playing;
            if (isPlaying || i == hovered)
            {
                g.setColour (isPlaying ? s.colours.highlight : s.colours.menuHighlight.withMultipliedAlpha (0.6f));
                g.fillRoundedRectangle (r.reduced (0, 1).toFloat(), corner);
            }

            auto area = r.reduced (6, 5);
            const auto picture = area.removeFromLeft (pictureWidth).withSizeKeepingCentre (pictureWidth, pictureHeight).toFloat();
            g.setColour (s.colours.display);
            g.fillRoundedRectangle (picture, 4.0f);
            if (row.card != nullptr)
                g.drawImage (row.card->picture, picture);
            area.removeFromLeft (10);
            const auto text = row.text.isEmpty() && row.card != nullptr ? row.card->description : row.text;
            auto top = text.isEmpty() ? area : area.removeFromTop (area.getHeight() / 2);
            const auto right = top.removeFromRight (62);
            if (row.card != nullptr)
            {
                const int waves = row.card->numWaves;
                g.setColour (s.colours.textDim);
                g.setFont (juce::Font (juce::FontOptions (11.0f)));
                g.drawText (waves > 0 ? juce::String (waves) + (waves == 1 ? " wave" : " waves") : juce::String ("can't be read"), right, juce::Justification::centredRight);
            }
            g.setColour (s.colours.text);
            g.setFont (juce::Font (juce::FontOptions (13.5f, juce::Font::bold)));
            g.drawText (row.entry->name, top, juce::Justification::centredLeft, true);
            if (text.isNotEmpty())
            {
                g.setColour (s.colours.textDim);
                g.setFont (juce::Font (juce::FontOptions (11.5f)));
                g.drawText (text, area, juce::Justification::centredLeft, true);
            }
        }
    }

    void mouseMove (const juce::MouseEvent& e) override { setHovered (at (e.y)); }
    void mouseExit (const juce::MouseEvent&) override   { setHovered (-1); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (const int i = at (e.y); i >= 0)
            browser.load (*rows[(size_t) i].entry);
    }

    /** Plays the one above or below what's playing. */
    void step (bool down)
    {
        const auto* osc = browser.getOscillator();
        if (osc == nullptr)
            return;
        std::vector<int> entries;
        int now = -1;
        for (int i = 0; i < (int) rows.size(); ++i)
            if (rows[(size_t) i].entry != nullptr)
            {
                if (rows[(size_t) i].key == keyOf (*osc))
                    now = (int) entries.size();
                entries.push_back (i);
            }
        if (entries.empty())
            return;
        const int next = now < 0 ? 0 : juce::jlimit (0, (int) entries.size() - 1, now + (down ? 1 : -1));
        const auto& row = rows[(size_t) entries[(size_t) next]];
        browser.load (*row.entry);
        reveal (row.key);
    }

    void reveal (const juce::String& key)
    {
        for (const auto& row : rows)
            if (row.entry != nullptr && row.key == key)
            {
                const auto view = browser.viewport.getViewArea();
                if (row.y.getStart() < view.getY() || row.y.getEnd() > view.getBottom())
                    browser.viewport.setViewPosition (0, juce::jmax (0, row.y.getStart() - view.getHeight() / 2 + rowHeight / 2));
                return;
            }
    }

private:
    int at (int y) const
    {
        for (int i = 0; i < (int) rows.size(); ++i)
            if (rows[(size_t) i].entry != nullptr && rows[(size_t) i].y.contains (y))
                return i;
        return -1;
    }
    void setHovered (int i)
    {
        if (std::exchange (hovered, i) == i)
            return;
        setMouseCursor (i >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }

    WavetableBrowser& browser;
    std::vector<Row> rows;
    InfoHeader about; // who made these, above them
    int hovered = -1;
};

//==============================================================================
class WavetableBrowser::SearchField : public juce::TextEditor
{
public:
    explicit SearchField (WavetableBrowser& b) : browser (b)
    {
        setTextToShowWhenEmpty ("Search wavetables", skin::get().colours.textDim);
        setFont (juce::Font (juce::FontOptions (13.5f)));
        setIndents (8, 5);
        onTextChange = [this] { browser.updateSearch(); };
        onReturnKey = [this] { browser.list->step (true); };
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey)
        {
            browser.list->step (key == juce::KeyPress::downKey);
            return true;
        }
        if (key == juce::KeyPress::escapeKey)
        {
            if (getText().isEmpty())
            {
                CloseButton::closeAround (browser);
                return true;
            }
            clear();
            browser.updateSearch();
            return true;
        }
        return juce::TextEditor::keyPressed (key);
    }

private:
    WavetableBrowser& browser;
};

//==============================================================================
WavetableBrowser::WavetableBrowser (Host h) : host (std::move (h)), sections (gallium::wavetables::sections())
{
    setWantsKeyboardFocus (true);

    searchField = std::make_unique<SearchField> (*this);
    addAndMakeVisible (*searchField);
    addAndMakeVisible (closeButton);

    sidebar = std::make_unique<Sidebar> (*this);
    sidebarViewport.setViewedComponent (sidebar.get(), false);
    sidebarViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (sidebarViewport);
    list = std::make_unique<List> (*this);
    viewport.setViewedComponent (list.get(), false);
    viewport.setScrollBarsShown (true, false);
    viewport.onMoved = [this] { readShown(); };
    addAndMakeVisible (viewport);

    empty.setFont (juce::Font (juce::FontOptions (12.5f)));
    empty.getProperties().set ("skinColour", "textDim");
    empty.setJustificationType (juce::Justification::centredTop);
    addChildComponent (empty);
    status.setFont (juce::Font (juce::FontOptions (12.0f)));
    status.getProperties().set ("skinColour", "textDim");
    status.setMinimumHorizontalScale (0.8f);
    addAndMakeVisible (status);

    loadButton.setTooltip ("Load a wavetable, or make one from any sound");
    loadButton.onClick = [this] { showLoadMenu(); };
    addAndMakeVisible (loadButton);
    folderButton.setTooltip ("Open your Wavetables folder. Put WAV files in it, in folders if you like, and they're listed here");
    folderButton.onClick = [this]
    {
        const auto folder = sections[(size_t) section].isPack ? sections[(size_t) section].folder : gallium::sounds::folder (gallium::sounds::Kind::wavetable);
        folder.createDirectory();
        folder.startAsProcess();
    };
    addAndMakeVisible (folderButton);

    // It opens where the one that's playing is.
    if (const auto* osc = getOscillator())
        for (int i = 0; i < (int) sections.size(); ++i)
            for (const auto& e : sections[(size_t) i].tables)
                if (keyOf (e) == keyOf (*osc))
                    section = i;

    setSize (520, 440);
    selectSection (section);
    if (const auto* osc = getOscillator())
        list->reveal (keyOf (*osc));
    isReady = true;
    readShown();
    startTimerHz (60);
}

WavetableBrowser::~WavetableBrowser()
{
    stopTimer();
}

OscillatorNode* WavetableBrowser::getOscillator() const
{
    const auto node = host.oscillator.lock();
    return dynamic_cast<OscillatorNode*> (node.get()); // it's the canvas's too, so it outlives this call
}

bool WavetableBrowser::isSearching() const { return searchField->getText().trim().isNotEmpty(); }

void WavetableBrowser::selectSection (int index)
{
    section = juce::jlimit (0, (int) sections.size() - 1, index);
    if (isSearching())
        searchField->clear();
    updateSearch();
}

void WavetableBrowser::updateSearch()
{
    const auto words = juce::StringArray::fromTokens (searchField->getText().toLowerCase(), " ", "");
    list->update (words);
    viewport.setViewPosition (0, 0);
    sidebar->repaint();
    const bool nothing = list->getRows().empty();
    empty.setText (! nothing ? juce::String()
                   : isSearching() ? "Nothing matches \"" + searchField->getText().trim() + "\"."
                   : juce::String ("Your own go here: WAV files in your Wavetables folder,\nfrom any synth. Click Open folder, and put them in it.\n\nLoad... plays one from anywhere else, or makes one\nfrom any sound."), juce::dontSendNotification);
    empty.setVisible (nothing);
    resized();
    readShown();
}

void WavetableBrowser::load (const Entry& entry)
{
    if (auto* osc = getOscillator())
    {
        const bool played = play (*osc, entry);
        tell (played ? juce::String() : "\"" + entry.name + "\" can't be read.", played);
    }
}

void WavetableBrowser::tell (const juce::String& message, bool worked)
{
    status.getProperties().set ("skinColour", worked ? "textDim" : "danger");
    status.setText (message, juce::dontSendNotification);
    status.sendLookAndFeelChange();
    list->repaint();
    if (host.onLoaded)
        host.onLoaded();
}

juce::String WavetableBrowser::loadFile (OscillatorNode& osc, const juce::File& file, bool& ok)
{
    const auto sound = gallium::sounds::open (file);
    ok = sound != nullptr && sound->audio != nullptr;
    if (! ok)
        return file.getFileName() + " can't be read here. If it's an audio file, convert it to WAV.";

    if (gallium::wavetables::isWavetable (sound))
    {
        osc.loadTable (file);
        osc.setWaveform (OscillatorNode::Waveform::wavetable);
        return "Loaded " + file.getFileNameWithoutExtension() + ".";
    }

    const auto waves = gallium::wavetables::makeFromSound (*sound->audio);
    ok = ! waves.empty();
    if (! ok)
        return file.getFileName() + " is silent.";
    const int count = (int) (waves.size() / (size_t) Wavetable::waveSize);
    osc.setOwnTable (waves.data(), count, file.getFileNameWithoutExtension());
    osc.setWaveform (OscillatorNode::Waveform::wavetable);
    return "Made " + juce::String (count) + " waves from " + file.getFileName() + ".";
}

void WavetableBrowser::showLoadMenu()
{
    const auto samplers = host.getSamplers ? host.getSamplers() : std::vector<std::pair<juce::String, std::shared_ptr<const gallium::sounds::Audio>>>();
    if (samplers.empty())
    {
        host.chooseFile();
        return;
    }

    juce::PopupMenu menu;
    menu.addItem (1, "Audio file...");
    menu.addSectionHeader ("Make one from a Sampler here");
    for (int i = 0; i < (int) samplers.size(); ++i)
        menu.addItem (10 + i, samplers[(size_t) i].first);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&loadButton),
                        [safeThis = juce::Component::SafePointer<WavetableBrowser> (this), samplers] (int result)
    {
        if (safeThis == nullptr || result <= 0)
            return;
        if (result == 1)
        {
            safeThis->host.chooseFile();
            return;
        }
        auto* osc = safeThis->getOscillator();
        const auto& [name, audio] = samplers[(size_t) (result - 10)];
        const auto waves = gallium::wavetables::makeFromSound (*audio);
        if (osc == nullptr || waves.empty())
        {
            safeThis->tell (name + " is silent.", false);
            return;
        }
        const int count = (int) (waves.size() / (size_t) Wavetable::waveSize);
        osc->setOwnTable (waves.data(), count, name);
        osc->setWaveform (OscillatorNode::Waveform::wavetable);
        safeThis->tell ("Made " + juce::String (count) + " waves from " + name + ".", true);
    });
}

void WavetableBrowser::step (OscillatorNode& osc, bool forwards)
{
    std::vector<Entry> all;
    for (auto& part : gallium::wavetables::sections())
        all.insert (all.end(), part.tables.begin(), part.tables.end());
    if (all.empty())
        return;
    const auto now = std::find_if (all.begin(), all.end(), [&osc] (const Entry& e) { return keyOf (e) == keyOf (osc); });
    const int count = (int) all.size();
    int next = now == all.end() ? 0 : (int) (now - all.begin()) + (forwards ? 1 : -1);
    for (int tries = 0; tries < count; ++tries, next += forwards ? 1 : -1)
        if (play (osc, all[(size_t) ((next % count + count) % count)]))
            return; // past any that can't be read
}

juce::String WavetableBrowser::displayName (const OscillatorNode& osc)
{
    if (osc.getTableName().isEmpty())
        return osc.getTableWaves().isArray() ? "Written in the patch" : "None";
    const auto name = gallium::sounds::Reference::fromString (osc.getTableName(), osc.isTableInPack()).getFileName();
    return name.containsChar ('.') ? name.upToLastOccurrenceOf (".", false, false) : name;
}

//==============================================================================
WavetableCards::Ptr WavetableCards::get (const Entry& entry)
{
    const auto& c = skin::get().colours;
    if (const auto colours = c.trace.getARGB() * 31u + c.display.getARGB(); std::exchange (drawnIn, colours) != colours || known.size() > 1000)
        known.clear();

    auto& k = known[entry.isBuiltIn() ? "built in/" + entry.name : entry.file.getFullPathName()];
    const auto modified = entry.isBuiltIn() ? juce::Time() : entry.file.getLastModificationTime();
    if (k.card != nullptr && k.modified == modified)
        return k.card;

    auto card = std::make_shared<Card>();
    if (! entry.isBuiltIn() && entry.description.isEmpty())
        card->description = gallium::wavetables::tagsOf (entry.file).description;
    const auto waves = gallium::wavetables::wavesOf (entry);
    card->numWaves = (int) (waves.size() / (size_t) Wavetable::waveSize);
    card->picture = juce::Image (juce::Image::ARGB, pictureWidth * 2, pictureHeight * 2, true);
    if (card->numWaves > 0)
    {
        juce::Graphics g (card->picture);
        g.addTransform (juce::AffineTransform::scale (2.0f));
        const auto area = juce::Rectangle<float> (0.0f, 0.0f, (float) pictureWidth, (float) pictureHeight).reduced (4.0f, 3.0f);
        if (card->numWaves == 1)
            wavepicture::drawAlone (g, waves.data(), 1, area.reduced (0.0f, 3.0f), 0.0f, c.trace, 1.2f);
        else
            wavepicture::drawStack (g, waves.data(), card->numWaves, area, 0.0f, 1.25f);
    }
    k = { modified, card };
    return card;
}

void WavetableBrowser::readShown()
{
    if (! isReady)
        return;

    // Now, before it's painted, so that nothing pops up a moment later. Only
    // files that take unusually long, on a slow disk say, follow as they come.
    const auto view = viewport.getViewArea();
    const auto start = juce::Time::getMillisecondCounter();
    for (auto& row : list->getRows())
        if (row.entry != nullptr && row.card == nullptr && row.y.intersects ({ view.getY(), view.getBottom() }))
        {
            row.card = cards->get (*row.entry);
            if (juce::Time::getMillisecondCounter() - start > 200)
                return;
        }
}

void WavetableBrowser::timerCallback()
{
    // The next one that hasn't been read, starting with those on show.
    const auto view = viewport.getViewArea();
    List::Row* next = nullptr;
    for (auto& row : list->getRows())
        if (row.entry != nullptr && row.card == nullptr)
        {
            const bool isShown = row.y.intersects ({ view.getY(), view.getBottom() });
            if (next == nullptr || isShown)
                next = &row;
            if (isShown)
                break;
        }
    if (next == nullptr)
        return;
    next->card = cards->get (*next->entry);
    list->repaint (0, next->y.getStart(), list->getWidth(), next->y.getLength());
}

void WavetableBrowser::lookAndFeelChanged()
{
    if (list == nullptr)
        return;
    for (auto& row : list->getRows())
        row.card = nullptr; // it's drawn in the skin's colours
    readShown();
}

bool WavetableBrowser::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey)
    {
        list->step (key == juce::KeyPress::downKey);
        return true;
    }
    if (const auto c = key.getTextCharacter(); c > ' ' && ! key.getModifiers().isCommandDown())
    {
        searchField->grabKeyboardFocus();
        searchField->insertTextAtCaret (juce::String::charToString (c));
        return true;
    }
    return false;
}

void WavetableBrowser::paint (juce::Graphics& g)
{
    const auto& s = skin::get();
    g.setColour (s.colours.menuBorder.withMultipliedAlpha (0.7f));
    g.drawVerticalLine (sidebarViewport.getRight() + 6, (float) sidebarViewport.getY(), (float) sidebarViewport.getBottom());
}

void WavetableBrowser::resized()
{
    auto area = getLocalBounds().reduced (10);
    auto top = area.removeFromTop (28);
    closeButton.setBounds (top.removeFromRight (CloseButton::size));
    top.removeFromRight (6);
    searchField->setBounds (top);
    area.removeFromTop (8);

    auto footer = area.removeFromBottom (26);
    loadButton.setBounds (footer.removeFromLeft (74));
    footer.removeFromLeft (6);
    folderButton.setBounds (footer.removeFromLeft (90));
    footer.removeFromLeft (10);
    status.setBounds (footer);
    area.removeFromBottom (8);

    sidebarViewport.setBounds (area.removeFromLeft (sidebarWidth));
    sidebar->setSize (sidebarWidth, juce::jmax (area.getHeight(), sidebar->getFullHeight()));
    if (sidebar->getFullHeight() > area.getHeight())
        sidebar->setSize (sidebarWidth - sidebarViewport.getScrollBarThickness(), sidebar->getFullHeight());
    area.removeFromLeft (13);
    viewport.setBounds (area);
    if (const int width = area.getWidth() - viewport.getScrollBarThickness() - 2; width != list->getWidth())
    {
        list->setSize (width, list->getHeight());
        list->update (juce::StringArray::fromTokens (searchField->getText().toLowerCase(), " ", ""));
    }
    empty.setBounds (area.withTrimmedTop (60));
}

} // namespace gallium::editor
