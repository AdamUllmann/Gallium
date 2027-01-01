#include <JuceHeader.h>

#include "LayoutCheck.h"
#include "Editor/NodeComponentFactory.h"
#include "Editor/NodeResizeGrip.h"
#include "Editor/SkinManager.h"
#include "Editor/UnitBox.h"
#include "Editor/WaveformEditor.h"
#include "Editor/WavetableView.h"
#include "Graph/Arrange.h"
#include "Graph/EffectLibrary.h"
#include "Graph/PatchLibrary.h"
#include "Graph/Project.h"
#include "Nodes/SubgraphNode.h"

#include <iostream>
#include <set>
#include <typeinfo>

namespace
{
    using gallium::editor::NodeComponent;

    /** A node as it can be: its properties, and which of its inputs have something in them. */
    struct Form
    {
        const char* type;
        const char* properties = "";
        const char* midi = ""; // the input a MIDI In is in
        juce::StringArray wired {};
    };

    std::vector<Form> forms()
    {
        std::vector<Form> all {
            { "MidiIn" }, { "MidiIn", R"("values": true, "low": 36, "high": 59)" },
            { "Arpeggiator" }, { "Arpeggiator", R"("values": true, "steps": 32)", "MIDI" }, { "Arpeggiator", R"("shape": "pattern")" },
            { "AudioToMidi" }, { "AudioToMidi", R"("values": true, "measure": "value")" }, { "AudioToMidi", R"("followpitch": true, "key": "C", "scale": "minor")" },
            { "Sampler" }, { "Sampler", R"("sample": "Drum Loop")", "MIDI" }, { "Sampler", R"("sample": "Drum Loop", "poly": true, "loop": true, "gate": true)", "MIDI" },
            { "Sampler", "", "", { "Left", "Right" } }, { "Sampler", "", "MIDI", { "Left" } },
            { "Delay" }, { "Delay", R"("timemode": "bpm")" }, { "Delay", R"("timemode": "samples")" },
            { "Random" }, { "Random", R"("timemode": "bpm")" }, { "Random", R"("timemode": "hz")" },
            { "Range" }, { "Range", R"("log": true)" }, { "Range", "", "", { "Mid" } },
            { "Visualizer" }, { "Visualizer", R"("displaymode": "spectrum")" }, { "Visualizer", R"("displaymode": "vectorscope")" },
            { "Envelope" }, { "Envelope", "", "MIDI" }, { "Filter" }, { "Shaper" }, { "Feedback" }, { "Math" }, { "Constant" }, { "Comment", R"("text": "A note")" },
            { "AudioInput" }, { "AudioOutput" }, { "GraphInput" }, { "GraphInput", R"("midi": true)" }, { "GraphOutput" },
        };
        for (const auto* wave : { R"("waveform": "saw")", R"("waveform": "wavetable")" })
            for (const auto* mode : { "", R"(, "freqmode": "bpm")" })
                for (const auto* extra : { "", R"(, "poly": true)", R"(, "poly": true, "voices": 128, "unison": 16)" })
                    for (const auto* midi : { "", "MIDI" })
                    {
                        static std::set<std::string> kept; // as long as the forms are
                        const auto* properties = kept.insert (std::string (wave) + mode + extra).first->c_str();
                        all.push_back ({ "Oscillator", properties, midi });
                        all.push_back ({ "Oscillator", properties, midi, { "Start Phase", "WT Position", "WT Blend", "Spread", "Phase Spread" } });
                    }
        for (const auto* properties : { R"("warps": ["bend"])", R"("warps": ["bend", "sync", "mirror", "squeeze"], "poly": true)", R"("waveform": "wavetable", "unison": 7, "sockets": ["spread", "width"], "warps": ["steps", "sync"])",
                                        R"("waveform": "saw", "freqmode": "bpm", "sockets": ["blend"], "warps": ["squeeze"])" })
        {
            all.push_back ({ "Oscillator", properties });
            all.push_back ({ "Oscillator", properties, "MIDI", { "Warp 1", "Spread" } });
        }
        return all;
    }

    juce::String describe (const Form& form)
    {
        return juce::String (form.type) + (*form.properties != 0 ? " { " + juce::String (form.properties) + " }" : "")
             + (*form.midi != 0 || ! form.wired.isEmpty() ? " wired into " + (juce::String (form.midi) + " " + form.wired.joinIntoString (", ")).trim() : "");
    }

    juce::String asText (const Form& form)
    {
        juce::StringArray cables;
        if (*form.midi != 0)
            cables.add (R"({ "from": "keys.MIDI", "to": "n.)" + juce::String (form.midi) + R"(" })");
        for (const auto& input : form.wired)
            cables.add (R"({ "from": "c.Out", "to": "n.)" + input + R"(" })");
        return R"({ "version": 10, "nodes": [ { "id": "keys", "type": "MidiIn" }, { "id": "c", "type": "Constant" }, { "id": "n", "type": ")" + juce::String (form.type)
             + R"(", "properties": { )" + form.properties + R"( } } ], "connections": [ )" + cables.joinIntoString (", ") + " ] }";
    }

    /** What's wrong with how `node` is laid out. */
    juce::StringArray problemsWith (gallium::Node& node, const NodeComponent& c)
    {
        juce::StringArray problems;
        const auto say = [] (juce::Rectangle<int> r) { return "(" + r.toString() + ")"; };

        // Its controls. A knob has room above and below it for the arc that shows a
        // macro's range, which the next line's may share.
        struct Part { const juce::Component* component; juce::Rectangle<int> area; };
        std::vector<Part> parts;
        for (const auto* child : c.getChildren())
            if (child->isVisible() && child->getBounds() != c.getLocalBounds() && dynamic_cast<const gallium::editor::NodeResizeGrip*> (child) == nullptr) // it's in a corner, whatever's there
            {
                const auto* slider = dynamic_cast<const juce::Slider*> (child);
                const bool isKnob = slider != nullptr && slider->getTextBoxPosition() == juce::Slider::TextBoxLeft;
                parts.push_back ({ child, isKnob ? child->getBounds().reduced (0, 2) : child->getBounds() });
            }
        const auto isIn = [] (const Part& unit, const Part& knob)
        {
            return dynamic_cast<const gallium::editor::UnitBox*> (unit.component) != nullptr && knob.area.contains (unit.area);
        };
        const auto isOnPicture = [] (const Part& button, const Part& picture) // on purpose: + Warp
        {
            return button.component->getProperties().contains ("onPicture") && picture.area.contains (button.area)
                && (dynamic_cast<const gallium::editor::WavePreview*> (picture.component) != nullptr || dynamic_cast<const gallium::editor::WavetableView*> (picture.component) != nullptr);
        };
        const auto nameOf = [] (const Part& part) { return juce::String (typeid (*part.component).name()).retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"); };
        for (size_t a = 0; a < parts.size(); ++a)
        {
            if (parts[a].area.isEmpty())
                problems.add ("a control isn't anywhere: " + nameOf (parts[a]));
            if (! c.getLocalBounds().contains (parts[a].area.reduced (3, 0))) // a knob's arc may touch the edge
                problems.add ("a control sticks out: " + nameOf (parts[a]) + " " + say (parts[a].area));
            for (size_t b = a + 1; b < parts.size(); ++b)
                if (parts[a].area.intersects (parts[b].area) && ! isIn (parts[a], parts[b]) && ! isIn (parts[b], parts[a]) && ! isOnPicture (parts[a], parts[b]) && ! isOnPicture (parts[b], parts[a]))
                    problems.add ("a control is over another: " + nameOf (parts[a]) + " " + say (parts[a].area) + " and " + nameOf (parts[b]) + " " + say (parts[b].area));
        }

        // The names of its sockets.
        struct Name { juce::String text; juce::Rectangle<float> area; };
        std::vector<Name> names;
        const juce::Font font (juce::FontOptions (12.5f));
        const auto nameAt = [&] (juce::Point<float> socket, const juce::String& text, bool isInput)
        {
            const float width = juce::GlyphArrangement::getStringWidth (font, text);
            names.push_back ({ text, { isInput ? socket.x + 8.0f : socket.x - 8.0f - width, socket.y - 6.0f, width, 12.0f } });
        };
        for (int i = 0; i < (int) node.inputs.size(); ++i)
            if (c.isInputShown (i))
                nameAt (c.getInputPortCenter (i), c.getInputName (i), true);
        for (int i = 0; i < c.getVisibleOutputCount(); ++i)
            nameAt (c.getOutputPortCenter (i), node.outputs[(size_t) i]->name, false);
        for (size_t a = 0; a < names.size(); ++a)
        {
            if (! c.getLocalBounds().toFloat().contains (names[a].area))
                problems.add ("a name sticks out: " + names[a].text);
            for (const auto& part : parts)
                if (part.area.toFloat().intersects (names[a].area))
                    problems.add ("a name is under a control: " + names[a].text + " and " + nameOf (part) + " " + say (part.area));
            for (size_t b = a + 1; b < names.size(); ++b)
                if (names[a].area.intersects (names[b].area))
                    problems.add ("a name is over another: " + names[a].text + " and " + names[b].text);
        }
        return problems;
    }

    juce::String size (juce::Rectangle<float> r) { return juce::String (juce::roundToInt (r.getWidth())) + " x " + juce::String (juce::roundToInt (r.getHeight())); }

    /** A patch from before 0.1.5 has room made in it for nodes that are wider now, and nothing else. */
    juce::StringArray problemsWithOlderPatches()
    {
        juce::StringArray problems;
        const auto patch = [] (const juce::String& more, double secondFilter)
        {
            return R"({ "format": "gallium-project", "version": 4, )" + more + R"("name": "t", "graphs": {}, "root": { "nodes": [
                { "id": "midi", "type": "MidiIn", "x": 1000, "y": 1000 }, { "id": "osc", "type": "Oscillator", "x": 1240, "y": 1000 }, { "id": "a", "type": "Filter", "x": 1440, "y": 1010 },
                { "id": "b", "type": "Filter", "x": )" + juce::String (secondFilter) + R"(, "y": 1000 }, { "id": "low", "type": "Math", "x": 1445, "y": 1400 }, { "id": "note", "type": "Comment", "x": 1000, "y": 700 },
                { "id": "out", "type": "AudioOutput", "x": 2400, "y": 1000 } ],
                "connections": [ { "from": "midi.MIDI", "to": "osc.MIDI" }, { "from": "osc.Out", "to": "a.Audio In" }, { "from": "a.Out", "to": "b.Audio In" }, { "from": "b.Out", "to": "out.Left" } ],
                "voiceboxes": [ { "id": "v", "voices": 4, "x": 1230, "y": 900, "w": 405, "h": 400 } ] } })";
        };
        const auto layout = [] (gallium::NodeGraph& graph)
        {
            juce::StringArray text;
            for (auto& n : graph.getNodes())
                text.add (n->id + " " + n->editorPosition.toString() + " " + size (gallium::roughBounds (*n)));
            for (auto& box : graph.voiceBoxes)
            {
                text.add ("box " + box.bounds.toString() + ":");
                for (auto* n : graph.nodesInVoiceBox (box))
                    text.add (n->id);
            }
            return text.joinIntoString (", ");
        };

        auto older = gallium::Project::load (patch ({}, 1640), {});
        if (! older.success)
            return { "an older patch doesn't load: " + older.error };
        auto& graph = *older.root;
        for (auto& a : graph.getNodes())
            for (auto& b : graph.getNodes())
                if (a != b && gallium::roughBounds (*a).intersects (gallium::roughBounds (*b)))
                    problems.add ("in an older patch, " + a->id + " is over " + b->id);
        const auto inBox = graph.nodesInVoiceBox (graph.voiceBoxes.front());
        if (inBox.size() != 2 || inBox[0]->id != "osc" || inBox[1]->id != "a")
            problems.add ("in an older patch, the voice box doesn't hold what it did: " + layout (graph));
        if (graph.findNode ("midi")->editorPosition != juce::Point<float> (1000.0f, 1000.0f) || graph.findNode ("low")->editorPosition.y != 1400.0f
            || graph.findNode ("low")->editorPosition.x - graph.findNode ("a")->editorPosition.x != 5.0f || graph.findNode ("out")->editorPosition.x < 2400.0f)
            problems.add ("in an older patch, more has moved than had to: " + layout (graph));
        if (gallium::roughBounds (*graph.findNode ("note")).getWidth() != 260.0f)
            problems.add ("in an older patch, a Comment isn't as wide as it was");

        // Saved and opened again, it's as it was left, however near to each other its nodes are.
        graph.findNode ("b")->editorPosition.x = graph.findNode ("a")->editorPosition.x + 200.0f;
        const auto left = layout (graph);
        gallium::Project project (graph);
        project.adopt (older);
        for (const auto& text : { project.toUndoSnapshotText(), juce::JSON::toString (project.toBundleVar()) })
            if (auto again = gallium::Project::load (text, {}); ! again.success || layout (*again.root) != left)
                problems.add ("a patch isn't laid out as it was saved");

        // And one with room in it stays as it is.
        for (const auto& text : { patch ({}, 1880).replace ("1240", "1300").replace ("1230", "1290").replace ("1440", "1580").replace ("1445", "1585").replace ("405", "560"),
                                  patch (R"("nodewidth": 240, )", 1640) })
            if (auto roomy = gallium::Project::load (text, {}); ! roomy.success || ! text.contains (R"("id": "b", "type": "Filter", "x": )" + juce::String (roomy.root->findNode ("b")->editorPosition.x, 0)))
                problems.add ("a patch with room for its nodes doesn't stay as it is: " + (roomy.success ? layout (*roomy.root) : roomy.error));
        return problems;
    }


    /** Every graph of a patch: the main one, and those inside it. */
    void visitGraphs (gallium::NodeGraph& graph, const std::function<void (gallium::NodeGraph&)>& visit)
    {
        visit (graph);
        for (auto& n : graph.getNodes())
            if (auto* sub = dynamic_cast<gallium::SubgraphNode*> (n.get()))
                visitGraphs (sub->getInnerGraph(), visit);
    }
}

bool checkLayout()
{
    bool ok = true;
    const auto fail = [&ok] (const juce::String& what)
    {
        std::cerr << "layout check: " << what << "\n";
        ok = false;
    };

    gallium::editor::MacroLinkController links;
    int count = 0;

    juce::SharedResourcePointer<gallium::skin::SkinManager> skins;
    const auto before = skins->getActiveId();
    bool isFirst = true; // the sizes are the same in every skin
    for (const auto& skin : skins->getSkins())
    {
        if (! skin.builtIn || ! skins->select (skin.id, false))
            continue;
        for (const auto& form : forms())
        {
            auto loaded = gallium::Project::load (asText (form), {});
            auto* node = loaded.success ? loaded.root->findNode ("n") : nullptr;
            if (node == nullptr)
            {
                fail (describe (form) + " doesn't load: " + loaded.error);
                continue;
            }
            const auto assumed = gallium::roughBounds (*node);
            const auto component = gallium::editor::createNodeComponent (*node, links, {});
            const auto real = component->getLocalBounds().toFloat();
            if (std::abs (assumed.getWidth() - real.getWidth()) > 1.0f || std::abs (assumed.getHeight() - real.getHeight()) > 1.0f)
                fail (describe (form) + " is " + size (real) + ", not " + size (assumed));
            for (const auto& problem : problemsWith (*node, *component))
                fail (skin.name + ": " + describe (form) + ": " + problem);
            if (isFirst)
                std::cout << size (real).paddedRight (' ', 11) << describe (form) << "\n";
            ++count;
        }
        isFirst = false;
    }
    skins->select (before, false);

    for (const auto& problem : problemsWithOlderPatches())
        fail (problem);

    // The patches, as they're drawn.
    std::vector<std::pair<juce::String, juce::String>> patches;
    for (const auto& demo : gallium::patches::demos())
        patches.emplace_back (demo.name, demo.builtInText);
    for (const auto& effect : gallium::effects::builtIn())
        patches.emplace_back (effect.name, effect.text);
    for (const auto& [name, text] : patches)
    {
        auto loaded = gallium::Project::load (text, {});
        if (! loaded.success)
        {
            fail (name + " doesn't load: " + loaded.error);
            continue;
        }
        gallium::Project project (*loaded.root);
        project.adopt (loaded);
        visitGraphs (*loaded.root, [&, patch = name] (gallium::NodeGraph& graph)
        {
            gallium::editor::NodeComponentContext context;
            context.project = &project;
            std::vector<std::pair<juce::String, juce::Rectangle<float>>> drawn;
            for (auto& n : graph.getNodes())
            {
                const auto assumed = gallium::roughBounds (*n);
                const auto component = gallium::editor::createNodeComponent (*n, links, context);
                const auto real = component->getLocalBounds().toFloat() + n->editorPosition;
                if (std::abs (assumed.getWidth() - real.getWidth()) > 1.0f || std::abs (assumed.getHeight() - real.getHeight()) > 1.0f)
                    fail (patch + ": " + n->id + " is " + size (real) + ", not " + size (assumed));
                for (const auto& problem : problemsWith (*n, *component))
                    fail (patch + ": " + n->id + ": " + problem);
                for (const auto& [id, area] : drawn)
                    if (area.intersects (real))
                        fail (patch + ": " + n->id + " is over " + id);
                drawn.emplace_back (n->id, real);
                ++count;
            }
        });
    }

    if (ok)
        std::cout << count << " nodes laid out\n";
    return ok && count > 0;
}
