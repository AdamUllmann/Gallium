#include "PatchBrowser.h"
#include "MenuPlacement.h"
#include "Skin.h"

#include <algorithm>

namespace gallium::editor
{

namespace
{
    constexpr int rowHeight = 50;
    constexpr int sidebarWidth = 156;

   #if JUCE_MAC
    const juce::String undoKey = "Cmd+Z";
   #else
    const juce::String undoKey = "Ctrl+Z";
   #endif
}

// -- The lists, down the left ---------------------------------------------------------

class PatchBrowser::Sidebar : public juce::Component
{
public:
    explicit Sidebar (PatchBrowser& b) : browser (b) {}

    void update()
    {
        const int height = juce::jmax (1, boundsOf ((int) browser.sections.size()).getY());
        const auto& view = browser.sidebarViewport;
        setSize (sidebarWidth - (height > view.getHeight() ? view.getScrollBarThickness() + 2 : 0), height); // room for the scroll bar
        repaint();
    }

    /** Where a list's name goes. The packs sit below a heading of their own. */
    juce::Rectangle<int> boundsOf (int index) const
    {
        return { 0, index * (sectionHeight + 4) + (index > yoursSection ? packsHeading : 0), getWidth(), sectionHeight };
    }

    void paint (juce::Graphics& g) override
    {
        const auto& s = skin::get();
        const float corner = juce::jmin (s.shape.controlCorner, 8.0f);
        const auto line = [&] (int y)
        {
            g.setColour (s.colours.menuBorder.withMultipliedAlpha (0.7f));
            g.drawHorizontalLine (y, 6.0f, (float) getWidth() - 6.0f);
        };

        for (int i = 0; i < (int) browser.sections.size(); ++i)
        {
            const auto& list = browser.sections[(size_t) i];
            const auto r = boundsOf (i);
            const bool chosen = i == browser.section && ! browser.isSearching();
            if (chosen || i == hovered)
            {
                g.setColour (chosen ? s.colours.highlight : s.colours.menuHighlight.withMultipliedAlpha (0.6f));
                g.fillRoundedRectangle (r.toFloat(), corner);
            }

            auto text = r.reduced (10, 0);
            g.setFont (juce::Font (juce::FontOptions (12.0f)));
            g.setColour (s.colours.textDim);
            g.drawText (juce::String ((int) list.patches.size()), text.removeFromRight (28), juce::Justification::centredRight);
            g.setFont (juce::Font (juce::FontOptions (13.5f, chosen ? juce::Font::bold : juce::Font::plain)));
            g.setColour (chosen ? s.colours.text : s.colours.textSecondary);
            g.drawText (list.name, text, juce::Justification::centredLeft, true);
        }

        // What comes with Gallium, then your own patches, then your packs.
        line (boundsOf (yoursSection).getY() - 2);
        if ((int) browser.sections.size() > yoursSection + 1)
        {
            const auto first = boundsOf (yoursSection + 1);
            line (first.getY() - packsHeading - 2);
            g.setColour (s.colours.textDim);
            g.setFont (juce::Font (juce::FontOptions (12.0f)));
            g.drawText ("Packs", first.withHeight (packsHeading).translated (0, -packsHeading).reduced (10, 0), juce::Justification::centredLeft);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override  { setHovered (at (e.getPosition())); }
    void mouseExit (const juce::MouseEvent&) override    { setHovered (-1); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int index = at (e.getPosition());
        if (index < 0)
            return;
        browser.selectSection (index);
        if (e.mods.isPopupMenu() && browser.sections[(size_t) index].pack.has_value())
            browser.showPackMenu();
    }

private:
    int at (juce::Point<int> p) const
    {
        for (int i = 0; i < (int) browser.sections.size(); ++i)
            if (boundsOf (i).contains (p))
                return i;
        return -1;
    }

    void setHovered (int index)
    {
        if (index != hovered)
        {
            hovered = index;
            setMouseCursor (index >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    static constexpr int sectionHeight = 30, packsHeading = 26;
    PatchBrowser& browser;
    int hovered = -1;
};

// -- The list of patches --------------------------------------------------------------

class PatchBrowser::List : public juce::Component
{
public:
    explicit List (PatchBrowser& b) : browser (b)
    {
        website.setFont (juce::Font (juce::FontOptions (12.5f)), false, juce::Justification::centredLeft);
        website.setMouseClickGrabsKeyboardFocus (false); // the arrow keys stay with the list
        addChildComponent (website);
    }

    void update()
    {
        // The patches, one below the other -- in a pack, below what the pack
        // is, and each group ("Bass") below its name.
        const auto& patches = browser.visible();
        rows.clear();
        about = {};
        int y = 0;
        const auto addRow = [&] (int height, int patch, const juce::String& heading)
        {
            rows.push_back ({ { y, y + height }, patch, heading });
            y += height;
        };

        const auto& pack = browser.sections[(size_t) browser.section].pack;
        const bool showingPack = pack.has_value() && ! browser.isSearching();
        if (showingPack)
        {
            const auto& s = skin::get();
            juce::AttributedString text;
            text.setWordWrap (juce::AttributedString::byWord);
            text.append (pack->describe(), juce::Font (juce::FontOptions (14.5f, juce::Font::bold)), s.colours.text);
            if (pack->description.isNotEmpty())
                text.append ("\n" + pack->description, juce::Font (juce::FontOptions (12.5f)), s.colours.textSecondary);
            const int width = juce::jmax (50, getWidth() - 24);
            about.createLayout (text, (float) width);
            const int height = juce::roundToInt (about.getHeight());
            if (pack->website.isNotEmpty())
            {
                // Always the address itself, so it's clear where it goes.
                const auto address = pack->website.fromFirstOccurrenceOf ("://", false, false);
                website.setButtonText ("More at " + (address.startsWith ("www.") ? address.substring (4) : address).trimCharactersAtEnd ("/"));
                website.setURL (juce::URL (pack->website));
                website.setTooltip (pack->website);
                website.setColour (juce::HyperlinkButton::textColourId, s.colours.accent);
                website.setBounds (11, height + 5, width, 20);
                website.changeWidthToFitText();
                website.setSize (juce::jmin (width, website.getWidth()), 20);
            }
            addRow (height + 14 + (pack->website.isNotEmpty() ? 20 : 0), -1, {});
        }
        website.setVisible (showingPack && pack->website.isNotEmpty());

        for (int i = 0; i < (int) patches.size(); ++i)
        {
            const auto& group = patches[(size_t) i].group;
            if (showingPack && group.isNotEmpty() && (i == 0 || group != patches[(size_t) i - 1].group))
                addRow (28, -1, group);
            addRow (rowHeight, i, {});
        }

        setSize (getWidth(), juce::jmax (1, y));
        repaint();
    }

    /** From the top of patch `index` (or its group's name, if it's the first of one) to its bottom. */
    juce::Range<int> rangeOf (int index) const
    {
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].patch == index)
                return rows[i].y.withStart (i > 0 && rows[i - 1].patch < 0 ? rows[i - 1].y.getStart() : rows[i].y.getStart());
        return {};
    }

    void paint (juce::Graphics& g) override
    {
        const auto& s = skin::get();
        const auto& patches = browser.visible();
        const float corner = juce::jmin (s.shape.controlCorner, 8.0f);
        const auto clip = g.getClipBounds();

        for (const auto& row : rows)
        {
            const juce::Rectangle<int> whole (0, row.y.getStart(), getWidth(), row.y.getLength());
            if (! clip.intersects (whole))
                continue;

            if (row.patch < 0)
            {
                if (row.heading.isEmpty())
                {
                    about.draw (g, whole.reduced (12, 2).toFloat());
                }
                else
                {
                    g.setColour (s.colours.textDim);
                    g.setFont (juce::Font (juce::FontOptions (12.5f)));
                    g.drawText (row.heading, whole.reduced (12, 3), juce::Justification::bottomLeft);
                }
                continue;
            }

            const auto& p = patches[(size_t) row.patch];
            const auto r = whole.reduced (0, 2);
            const bool loaded = p.key() == browser.loadedKey;

            if (loaded || row.patch == hovered)
            {
                g.setColour (loaded ? s.colours.highlight : s.colours.menuHighlight.withMultipliedAlpha (0.6f));
                g.fillRoundedRectangle (r.toFloat(), corner);
            }

            auto text = r.reduced (12, 6);
            auto nameRow = p.description.isNotEmpty() ? text.removeFromTop (20) : text;
            if (loaded || browser.isSearching())
            {
                // Which list a result is from.
                g.setColour (loaded ? s.colours.accent : s.colours.textDim);
                g.setFont (juce::Font (juce::FontOptions (11.5f)));
                g.drawText (loaded ? juce::String ("Loaded") : p.category, nameRow.removeFromRight (loaded ? 60 : 130),
                            juce::Justification::centredRight, true);
            }
            g.setColour (s.colours.text);
            g.setFont (juce::Font (juce::FontOptions (14.5f, juce::Font::bold)));
            g.drawText (p.name, nameRow, juce::Justification::centredLeft, true);

            g.setColour (s.colours.textDim);
            g.setFont (juce::Font (juce::FontOptions (12.5f)));
            if (p.description.isNotEmpty())
                g.drawText (p.description, text, juce::Justification::centredLeft, true);
        }
    }

    void lookAndFeelChanged() override                   { update(); } // the pack's own text keeps its colours
    void mouseMove (const juce::MouseEvent& e) override  { setHovered (patchAt (e.y)); }
    void mouseExit (const juce::MouseEvent&) override    { setHovered (-1); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (const int patch = patchAt (e.y); patch >= 0)
            browser.load (patch);
    }

private:
    struct Row { juce::Range<int> y; int patch; juce::String heading; };

    int patchAt (int y) const
    {
        for (const auto& row : rows)
            if (row.y.contains (y))
                return row.patch;
        return -1;
    }

    void setHovered (int patch)
    {
        if (patch != hovered)
        {
            hovered = patch;
            setMouseCursor (patch >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    PatchBrowser& browser;
    std::vector<Row> rows;
    juce::TextLayout about;
    juce::HyperlinkButton website; // the pack maker's, below that
    int hovered = -1;
};

// -- The search box ----------------------------------------------------------------

// Up and Down still step through the list while typing here, and Escape
// clears the search before it closes the browser.
class PatchBrowser::SearchField : public juce::TextEditor
{
public:
    explicit SearchField (PatchBrowser& b) : browser (b)
    {
        setTextToShowWhenEmpty ("Search patches", skin::get().colours.textDim);
        setFont (juce::Font (juce::FontOptions (13.5f)));
        setIndents (8, 5);
        onTextChange = [this] { browser.updateSearch(); };
        onReturnKey = [this] { if (! browser.visible().empty()) browser.load (0); };
        onEscapeKey = [this]
        {
            if (getText().isNotEmpty())
                clear(), browser.updateSearch();
            else
                browser.hide();
        };
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey)
        {
            browser.stepThroughList (key == juce::KeyPress::downKey);
            return true;
        }
        return juce::TextEditor::keyPressed (key);
    }

private:
    PatchBrowser& browser;
};

// -- The browser ------------------------------------------------------------------

PatchBrowser::PatchBrowser()
{
    setWantsKeyboardFocus (true);

    titleLabel.setText ("Patches", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
    addAndMakeVisible (titleLabel);

    hintLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    hintLabel.getProperties().set ("skinColour", "textDim");
    hintLabel.setMinimumHorizontalScale (0.8f);
    addAndMakeVisible (hintLabel);
    setHint ({});

    emptyLabel.setFont (juce::Font (juce::FontOptions (13.0f)));
    emptyLabel.getProperties().set ("skinColour", "textDim");
    emptyLabel.setJustificationType (juce::Justification::centredTop);
    addChildComponent (emptyLabel);

    addPackButton.setTooltip ("Add a pack of patches (a .galliumpack file). You can also drop one anywhere on Gallium.");
    addPackButton.onClick = [this] { if (onAddPack) onAddPack(); };
    addAndMakeVisible (addPackButton);

    openFolderButton.setTooltip ("Show your patches folder, " + gallium::patches::userFolder().getFullPathName());
    openFolderButton.onClick = [] { gallium::patches::userFolder().startAsProcess(); };
    addChildComponent (openFolderButton);

    packButton.setTooltip ("Open this pack's folder, save it as a file to share, or remove it");
    packButton.onClick = [this] { showPackMenu(); };
    addChildComponent (packButton);

    doneButton.getProperties().set ("skinRole", "primary");
    doneButton.onClick = [this] { hide(); };
    addAndMakeVisible (doneButton);

    sections = { { "Instruments", {}, {} }, { "Effects", {}, {} }, { "Tutorials", {}, {} }, { "Your patches", {}, {} } };
    for (auto& p : gallium::patches::demos())
        sections[p.category == "Effects" ? 1 : p.category == "Tutorials" ? 2 : 0].patches.push_back (p);

    searchField = std::make_unique<SearchField> (*this);
    addAndMakeVisible (*searchField);

    sidebar = std::make_unique<Sidebar> (*this);
    sidebarViewport.setViewedComponent (sidebar.get(), false);
    sidebarViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (sidebarViewport);

    list = std::make_unique<List> (*this);
    viewport.setViewedComponent (list.get(), false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
}

PatchBrowser::~PatchBrowser() = default;

void PatchBrowser::show()
{
    refresh ({});
    setVisible (true);
    toFront (true);
    grabKeyboardFocus();
}

void PatchBrowser::hide()
{
    setVisible (false);
}

void PatchBrowser::showPack (const juce::String& name, const juce::String& message)
{
    show();
    for (int i = yoursSection + 1; i < (int) sections.size(); ++i)
        if (sections[(size_t) i].name == name)
            selectSection (i);
    setHint (message);
}

void PatchBrowser::refresh (const juce::String& message)
{
    refreshPatches();
    setHint (message);
}

void PatchBrowser::setHint (const juce::String& text)
{
    hintLabel.setText (text.isNotEmpty() ? text
                                         : "Click a patch to load it, or use the arrow keys. Type to search. " + undoKey + " brings back what you had.",
                       juce::dontSendNotification);
}

void PatchBrowser::setLoadedKey (const juce::String& key)
{
    loadedKey = key;
    list->repaint();
}

namespace
{
    /** Changes whenever a file or folder is put in, or taken out of, the patches or packs folder. */
    juce::String whatsInTheFolders()
    {
        juce::String s;
        for (const auto& f : { gallium::patches::userFolder(), gallium::packs::folder() })
            s << f.getFullPathName() << f.getLastModificationTime().toMilliseconds() << " "
              << f.getNumberOfChildFiles (juce::File::findFilesAndDirectories) << "\n";
        return s;
    }
}

void PatchBrowser::visibilityChanged()
{
    if (isVisible())
        startTimer (1500);
    else
        stopTimer();
}

void PatchBrowser::timerCallback()
{
    if (! isSearching() && whatsInTheFolders() != listedFolders)
    {
        const auto position = viewport.getViewPosition();
        refreshPatches();
        viewport.setViewPosition (position);
    }
    if (onLookForPacks)
        onLookForPacks();
}

void PatchBrowser::refreshPatches()
{
    listedFolders = whatsInTheFolders();

    // Your patches and packs can change between visits (a new save, a file
    // dropped in). Stay on the same list, if it's still there.
    const auto chosen = sections[(size_t) section].name;

    sections[yoursSection].patches = gallium::patches::userPatches();
    sections.resize (yoursSection + 1);
    for (auto& pack : gallium::packs::installed())
    {
        auto patches = pack.patches;
        sections.push_back ({ pack.name, std::move (patches), std::move (pack) });
    }

    int index = juce::jmin (section, yoursSection);
    for (int i = yoursSection + 1; i < (int) sections.size() && section > yoursSection; ++i)
        if (sections[(size_t) i].name == chosen)
            index = i;
    selectSection (index);
}

const std::vector<gallium::patches::Patch>& PatchBrowser::visible() const
{
    return isSearching() ? searchResults : sections[(size_t) section].patches;
}

bool PatchBrowser::isSearching() const
{
    return searchingFor.isNotEmpty();
}

void PatchBrowser::updateSearch()
{
    // Every word typed has to appear in the patch's name, description, list or group.
    searchingFor = searchField->getText().trim();
    const auto words = juce::StringArray::fromTokens (searchingFor.toLowerCase(), " ", "");
    const auto allIn = [&words] (const juce::String& text)
    {
        return std::all_of (words.begin(), words.end(), [&text] (const auto& w) { return text.containsIgnoreCase (w); });
    };
    searchResults.clear();

    for (const auto& s : sections)
        for (const auto& p : s.patches)
        {
            if (allIn (p.name + " " + p.description + " " + p.category + " " + p.group))
                searchResults.push_back (p);
        }

    // Patches called that before ones that only mention it: Enter loads the first.
    std::stable_partition (searchResults.begin(), searchResults.end(), [&allIn] (const auto& p) { return allIn (p.name); });

    emptyLabel.setVisible (visible().empty());
    if (isSearching())
    {
        emptyLabel.setText ("No patches match \"" + searchingFor + "\".", juce::dontSendNotification);
        openFolderButton.setVisible (false); // they're about the chosen list, which isn't showing
        packButton.setVisible (false);
    }
    else
    {
        selectSection (section); // puts back the list's own empty text and buttons
    }

    list->update();
    sidebar->update();
    viewport.setViewPosition (0, 0);
}

void PatchBrowser::selectSection (int index)
{
    const auto newSection = juce::jlimit (0, (int) sections.size() - 1, index);
    if (newSection != section)
        setHint ({});
    section = newSection;

    // Picking a list ends a search.
    if (isSearching())
    {
        searchField->clear();
        searchingFor.clear();
        searchResults.clear();
    }

    const bool yours = section == yoursSection;
    openFolderButton.setVisible (yours);
    packButton.setVisible (section > yoursSection);
    emptyLabel.setVisible (visible().empty());
    emptyLabel.setText (yours ? "No patches here yet. Save a project into\n" + gallium::patches::userFolder().getFullPathName()
                                    + "\n(where Save starts) and it appears here."
                              : "No patches.",
                        juce::dontSendNotification);

    sidebar->update();
    const auto row = sidebar->boundsOf (section);
    sidebarViewport.setViewPosition (0, juce::jlimit (juce::jmax (0, row.getBottom() - sidebarViewport.getMaximumVisibleHeight()),
                                                      juce::jmax (0, row.getY()), sidebarViewport.getViewPositionY()));
    list->update();
    viewport.setViewPosition (0, 0);
}

void PatchBrowser::showPackMenu()
{
    if (! sections[(size_t) section].pack.has_value())
        return;

    juce::PopupMenu menu;
    menu.addItem (1, "Open its folder");
    menu.addItem (2, "Save as a pack file...");
    menu.addSeparator();
    menu.addItem (3, "Remove this pack...");
    menu.showMenuAsync (menuAtMouse (*this),
        [safeThis = juce::Component::SafePointer<PatchBrowser> (this), pack = *sections[(size_t) section].pack] (int result)
        {
            if (safeThis == nullptr)
                return;
            if (result == 1)
                pack.folder.startAsProcess();
            else if (result == 2 && safeThis->onSavePackFile)
                safeThis->onSavePackFile (pack);
            else if (result == 3 && safeThis->onRemovePack)
                safeThis->onRemovePack (pack);
        });
}

void PatchBrowser::load (int index)
{
    const auto& patches = visible();
    if (index < 0 || index >= (int) patches.size())
        return;

    const auto patch = patches[(size_t) index]; // a copy: loading may refresh the lists
    setLoadedKey (patch.key());

    // Keep it in view (the arrow keys can step off the bottom).
    const auto y = list->rangeOf (index);
    auto pos = viewport.getViewPosition();
    if (y.getStart() < pos.y) pos.y = y.getStart();
    else if (y.getEnd() > pos.y + viewport.getMaximumVisibleHeight()) pos.y = y.getEnd() - viewport.getMaximumVisibleHeight();
    viewport.setViewPosition (pos);

    if (onLoad)
        onLoad (patch);
}

juce::Rectangle<int> PatchBrowser::cardBounds() const
{
    const int width = juce::jmin (680, getWidth() - 48);
    const int height = juce::jmin (520, getHeight() - 48);
    return getLocalBounds().withSizeKeepingCentre (width, height);
}

void PatchBrowser::resized()
{
    auto area = cardBounds().reduced (22, 16);

    auto titleRow = area.removeFromTop (32);
    searchField->setBounds (titleRow.removeFromRight (220).withSizeKeepingCentre (220, 28));
    titleLabel.setBounds (titleRow);
    hintLabel.setBounds (area.removeFromTop (22));
    area.removeFromTop (14);

    auto footer = area.removeFromBottom (28);
    doneButton.setBounds (footer.removeFromRight (90));
    addPackButton.setBounds (footer.removeFromLeft (120));
    footer.removeFromLeft (8);
    openFolderButton.setBounds (footer.removeFromLeft (110));
    packButton.setBounds (openFolderButton.getBounds());
    area.removeFromBottom (14);

    sidebarViewport.setBounds (area.removeFromLeft (sidebarWidth));
    sidebar->update();

    area.removeFromLeft (10);
    viewport.setBounds (area);
    list->setSize (area.getWidth() - viewport.getScrollBarThickness() - 2, list->getHeight());
    list->update();
    emptyLabel.setBounds (area.reduced (8, 24));
}

void PatchBrowser::paint (juce::Graphics& g)
{
    const auto& s = skin::get();
    g.fillAll (s.colours.overlay);

    const auto card = cardBounds().toFloat();
    const float corner = juce::jmax (s.shape.controlCorner, s.shape.nodeCorner);
    skin::drawShadow (g, card, corner, 28.0f, 1.5f);
    g.setColour (s.colours.dialog);
    g.fillRoundedRectangle (card, corner);
    g.setColour (s.colours.menuBorder);
    g.drawRoundedRectangle (card.reduced (0.5f), corner, 1.0f);
}

void PatchBrowser::mouseDown (const juce::MouseEvent& e)
{
    // A click on the dimmed area around the card closes it.
    if (! cardBounds().contains (e.getPosition()))
        hide();
}

bool PatchBrowser::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        hide();
        return true;
    }

    // Up and down step through the list, loading each patch.
    if (key == juce::KeyPress::downKey || key == juce::KeyPress::upKey)
    {
        stepThroughList (key == juce::KeyPress::downKey);
        return true;
    }

    // Left and right switch lists.
    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
    {
        selectSection (section + (key == juce::KeyPress::rightKey ? 1 : -1));
        return true;
    }

    // Typing anything else starts a search.
    if (const auto c = key.getTextCharacter(); c > ' ' && ! key.getModifiers().isCommandDown() && ! key.getModifiers().isCtrlDown())
    {
        searchField->grabKeyboardFocus();
        searchField->insertTextAtCaret (juce::String::charToString (c));
        return true;
    }

    return false;
}

void PatchBrowser::stepThroughList (bool down)
{
    const auto& patches = visible();
    if (patches.empty())
        return;

    int current = -1;
    for (int i = 0; i < (int) patches.size(); ++i)
        if (patches[(size_t) i].key() == loadedKey)
            current = i;

    const int next = current < 0 ? 0 : juce::jlimit (0, (int) patches.size() - 1, current + (down ? 1 : -1));
    if (next != current)
        load (next);
}

} // namespace gallium::editor
