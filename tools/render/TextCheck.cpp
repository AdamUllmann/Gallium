#include <JuceHeader.h>

#include "TextCheck.h"
#include "Graph/Arrange.h"
#include "Graph/CanvasGeometry.h"
#include "Graph/GraphState.h"
#include "Graph/GraphText.h"
#include "Graph/NodeGraph.h"
#include "Graph/NodeTypes.h"
#include "Graph/PatchLibrary.h"
#include "Graph/Project.h"
#include "Graph/VoiceGroup.h"
#include "Nodes/OscillatorNode.h"
#include "Nodes/SubgraphNode.h"

#include <iostream>
#include <set>

namespace
{
    std::vector<std::set<juce::String>> boxMembers (const gallium::NodeGraph& graph)
    {
        std::vector<std::set<juce::String>> all;
        for (auto& box : graph.voiceBoxes)
        {
            std::set<juce::String> ids;
            for (auto* n : graph.nodesInVoiceBox (box))
                ids.insert (n->id);
            all.push_back (ids);
        }
        return all;
    }

    /** The first two nodes drawn over each other, or an empty string. */
    juce::String overlap (const gallium::NodeGraph& graph, const juce::StringArray& onlyThese = {})
    {
        auto& nodes = graph.getNodes();
        for (size_t a = 0; a < nodes.size(); ++a)
            for (size_t b = a + 1; b < nodes.size(); ++b)
                if (onlyThese.isEmpty() || onlyThese.contains (nodes[a]->id) || onlyThese.contains (nodes[b]->id))
                    if (gallium::roughBounds (*nodes[a]).intersects (gallium::roughBounds (*nodes[b])))
                        return nodes[a]->id + " and " + nodes[b]->id;
        return {};
    }

    /** Loads `text` and gives back what it's saved as, and the graph to look at. */
    struct Reopened
    {
        explicit Reopened (const juce::String& text) : loaded (gallium::Project::load (text, {}))
        {
            if (! loaded.success)
                return;
            project = std::make_unique<gallium::Project> (*loaded.root);
            project->adopt (loaded);
            saved = project->toUndoSnapshotText();
            version = (int) juce::JSON::parse (saved)["version"];
        }

        gallium::OscillatorNode* oscillator (const juce::String& id) const
        {
            return loaded.success ? dynamic_cast<gallium::OscillatorNode*> (loaded.root->findNode (id)) : nullptr;
        }

        gallium::Project::LoadResult loaded;
        std::unique_ptr<gallium::Project> project;
        juce::String saved;
        int version = 0;
    };

    /** A patch says which Gallium it needs, and one that uses nothing new must still
        open in the versions before (docs/dev/COMPATIBILITY.md). An Oscillator's Start
        Phase was called Phase until file version 9: patches from before then must
        still find it, whatever is now called Phase. */
    bool checkVersions()
    {
        struct Extra { juce::String cables, macros, properties, nodes; };
        const auto patch = [] (int version, const Extra& extra)
        {
            return R"({ "format": "gallium-project", "version": )" + juce::String (version) + R"(, "name": "t", "graphs": {}, "root": { "id": "main", "name": "t", "nodes": [
                { "id": "a", "type": "Oscillator" }, { "id": "b", "type": "Oscillator", "properties": { "volume": 0.5)" + extra.properties + R"( } },
                { "id": "out", "type": "AudioOutput" })" + extra.nodes + R"( ],
                "connections": [ { "from": "b.Out", "to": "out.Left" })" + extra.cables + R"( ], "macros": [)" + extra.macros + R"(] } })";
        };
        const auto cable = [] (const char* input) { return R"(, { "from": "a.Out", "to": "b.)" + juce::String (input) + R"(" })"; };
        const auto macro = [] (const char* input)
        {
            return R"({ "id": "m", "name": "m", "color": "#ffffff", "value": 0.5, "targets": [ { "node": "b", "input": ")" + juce::String (input) + R"(", "min": 0, "max": 1 } ] })";
        };

        bool ok = true;
        const auto expect = [&ok] (bool condition, const juce::String& what)
        {
            if (! condition)
                std::cerr << "text check: " << what << "\n";
            ok = ok && condition;
        };

        using Mode = gallium::InputSourceMode;
        // What's in b's Phase and Start Phase once it's open, the version it's saved as, and that this opens the same.
        const auto opens = [&] (const juce::String& text, Mode phase, Mode startPhase, float startsAt, int version, const juce::String& what)
        {
            const Reopened first (text);
            const auto* b = first.oscillator ("b");
            if (b == nullptr)
                return expect (false, what + " doesn't load: " + first.loaded.error);
            expect (b->phaseInput.mode.load() == phase && b->startPhaseInput.mode.load() == startPhase
                        && juce::approximatelyEqual (b->startPhaseInput.constantValue.load(), startsAt), what + " doesn't go where it should");
            expect (first.version == version, what + " is saved as version " + juce::String (first.version) + ", not " + juce::String (version));
            expect (! first.saved.contains ("\"phase\"") && ! first.saved.contains (".FM"), what + " is saved under an old name");
            const Reopened again (first.saved);
            expect (again.loaded.success && again.saved == first.saved, what + " isn't the same once it's saved and opened again");
        };

        opens (patch (4, {}), Mode::constant, Mode::constant, 0.0f, 4, "an Oscillator with nothing in Phase");
        opens (patch (4, { {}, {}, R"(, "phase": 0)", {} }), Mode::constant, Mode::constant, 0.0f, 4, "an old Oscillator with Phase at 0");
        opens (patch (4, { {}, {}, {}, R"(, { "id": "c", "type": "AudioToMidi" })" }), Mode::constant, Mode::constant, 0.0f, 7, "an Audio to MIDI");

        opens (patch (9, { cable ("Phase"), {}, {}, {} }), Mode::connection, Mode::constant, 0.0f, 9, "a cable into Phase");
        opens (patch (9, { {}, macro ("Phase"), {}, {} }), Mode::macro, Mode::constant, 0.0f, 9, "a macro on Phase");
        opens (patch (9, { cable ("FM"), {}, {}, {} }), Mode::connection, Mode::constant, 0.0f, 9, "a cable into FM");
        opens (patch (9, { cable ("Phase (FM)"), {}, {}, {} }), Mode::connection, Mode::constant, 0.0f, 9, "a cable into Phase (FM)");
        opens (patch (9, { cable ("Start Phase"), {}, {}, {} }), Mode::constant, Mode::connection, 0.0f, 9, "a cable into Start Phase");
        opens (patch (9, { {}, {}, R"(, "startphase": 0.25)", {} }), Mode::constant, Mode::constant, 0.25f, 9, "a Start Phase of 0.25");

        opens (patch (6, { cable ("Phase"), {}, {}, {} }), Mode::constant, Mode::connection, 0.0f, 9, "an old cable into Phase");
        opens (patch (6, { {}, macro ("Phase"), {}, {} }), Mode::constant, Mode::macro, 0.0f, 9, "an old macro on Phase");
        opens (patch (6, { {}, {}, R"(, "phase": 0.25)", {} }), Mode::constant, Mode::constant, 0.25f, 9, "an old Phase of 0.25");

        // The same in a graph the patch uses, with and without a version of its own.
        for (const auto* own : { "", R"("version": 6, )" })
        {
            const Reopened used (R"({ "format": "gallium-project", "version": 6, "name": "t", "root": { "id": "main", "name": "t",
                "nodes": [ { "id": "s", "type": "Subgraph", "properties": { "graph": "g" } }, { "id": "out", "type": "AudioOutput" } ], "connections": [ { "from": "s.Out", "to": "out.Left" } ] },
                "graphs": { "g": { "format": "gallium-graph", )" + juce::String (own) + R"("id": "g", "name": "g", "nodes": [ { "id": "a", "type": "Random" }, { "id": "b", "type": "Oscillator" },
                { "id": "o", "type": "GraphOutput" } ], "connections": [ { "from": "a.Out", "to": "b.Phase" }, { "from": "b.Out", "to": "o.In" } ] } } })");
            const auto* sub = used.loaded.success ? dynamic_cast<gallium::SubgraphNode*> (used.loaded.root->findNode ("s")) : nullptr;
            const auto* inside = sub != nullptr ? dynamic_cast<gallium::OscillatorNode*> (sub->getInnerGraph().findNode ("b")) : nullptr;
            expect (inside != nullptr && inside->startPhaseInput.mode.load() == Mode::connection && inside->phaseInput.mode.load() == Mode::constant && used.version == 9,
                    "an old cable into Phase inside a subgraph doesn't go where it should " + used.loaded.error);
        }

        // All of a graph that the patch uses is saved: its voice boxes and how late it is, too.
        {
            const Reopened first (R"({ "format": "gallium-project", "version": 10, "name": "t", "root": { "id": "main", "name": "t", "latency": 5,
                "nodes": [ { "id": "s", "type": "Subgraph", "properties": { "graph": "g" } }, { "id": "out", "type": "AudioOutput" } ], "connections": [ { "from": "s.Out", "to": "out.Left" } ] },
                "graphs": { "g": { "id": "g", "name": "g", "latency": 12, "voiceboxes": [ { "id": "v", "nodes": [ "b" ], "voices": 3 } ],
                "nodes": [ { "id": "b", "type": "Oscillator" }, { "id": "o", "type": "GraphOutput" } ], "connections": [ { "from": "b.Out", "to": "o.In" } ] } } })");
            const auto inside = [] (const Reopened& r) -> const gallium::NodeGraph*
            {
                const auto* sub = r.loaded.success ? dynamic_cast<gallium::SubgraphNode*> (r.loaded.root->findNode ("s")) : nullptr;
                return sub != nullptr ? &sub->getInnerGraph() : nullptr;
            };
            const auto isWhole = [&inside] (const Reopened& r)
            {
                const auto* g = inside (r);
                return g != nullptr && boxMembers (*g) == std::vector<std::set<juce::String>> { { "b" } } && g->voiceBoxes.front().voices == 3
                    && juce::exactlyEqual (g->latency, 12.0) && juce::exactlyEqual (r.loaded.root->latency, 5.0);
            };
            const Reopened again (first.saved);
            expect (isWhole (first), "a graph inside a patch doesn't open whole " + first.loaded.error);
            expect (isWhole (again) && again.saved == first.saved, "a graph inside a patch loses its voice box or its latency when it's saved");
        }

        // Text without a version: copied out of an older Gallium if it has positions, or else written by hand, today.
        for (const bool copied : { true, false })
        {
            auto text = juce::String (R"({ "nodes": [ { "id": "a", "type": "Oscillator" POS }, { "id": "b", "type": "Oscillator" POS } ], "connections": [ { "from": "a.Out", "to": "b.Phase" } ] })")
                            .replace ("POS", copied ? R"(, "x": 10, "y": 10)" : "");
            const auto parsed = gallium::parseGraphFromText (text);
            const auto* b = parsed.success ? dynamic_cast<gallium::OscillatorNode*> (parsed.graph->findNode ("b")) : nullptr;
            expect (b != nullptr && (copied ? b->startPhaseInput : b->phaseInput).mode.load() == Mode::connection, copied ? "nodes copied out of an older Gallium lose their Phase" : "text written by hand can't wire into Phase");
        }
        return ok;
    }

    /** In a voice box a node is played by copies of itself. Whatever's changed on it
        reaches them, and so does changing it back, though what's back to normal is
        left out of a node's settings. */
    bool checkVoicesFollow()
    {
        struct Setting { gallium::NodeType type; const char* changed; const char* back; };
        const Setting settings[] = {
            { gallium::NodeType::oscillator, R"({ "waveform": "saw", "unison": 7, "spacing": "even", "stack": "octaveup", "fullrange": true, "warps": ["steps", "sync"], "warp2": 0.4 })",
                                             R"({ "waveform": "sine", "unison": 1, "spacing": "smooth", "stack": "none", "fullrange": false, "warps": [] })" },
            { gallium::NodeType::envelope,   R"({ "restart": false, "attackcurve": 0.5, "decaycurve": 0.5, "releasecurve": 0.5 })",
                                             R"({ "restart": true, "attackcurve": 0, "decaycurve": -0.45, "releasecurve": -0.45 })" },
            { gallium::NodeType::range,      R"({ "log": true, "zerotoone": true })", R"({ "log": false, "zerotoone": false })" },
            { gallium::NodeType::sampler,    R"({ "loop": true, "root": 48 })", R"({ "loop": false, "root": 60 })" },
            { gallium::NodeType::filter,     R"({ "filtertype": "highpass", "slope": 24 })", R"({ "filtertype": "lowpass", "slope": 12 })" },
        };

        bool ok = true;
        for (const auto& setting : settings)
        {
            const auto node = std::shared_ptr<gallium::Node> (gallium::createNode (setting.type, "n"));
            node->prepare (48000.0, 64);
            gallium::VoiceGroup voices ({ node }, 2, false);
            for (const auto* to : { setting.changed, setting.back })
            {
                juce::String error;
                bool same = gallium::applyNodeProperties (*node, juce::JSON::parse (juce::String (to)), error);
                voices.syncSettings();
                for (const auto& copy : voices.members.front().clones)
                    same = same && juce::JSON::toString (gallium::serializeNodeProperties (*copy)) == juce::JSON::toString (gallium::serializeNodeProperties (*node));
                if (! same)
                    std::cerr << "text check: in a voice box, " << node->displayName << " doesn't follow " << to << " " << error << "\n";
                ok = ok && same;
            }
        }
        return ok;
    }
}

bool checkText()
{
    bool ok = checkVersions();
    ok = checkVoicesFollow() && ok;
    int graphs = 0, boxes = 0;

    for (auto& demo : gallium::patches::demos())
    {
        auto loaded = gallium::Project::load (demo.builtInText, {});
        if (! loaded.success)
        {
            std::cerr << "text check: " << demo.name << " doesn't load: " << loaded.error << "\n";
            ok = false;
            continue;
        }
        gallium::NodeGraph& root = *loaded.root;
        gallium::Project project (root);
        project.adopt (loaded);

        const auto expect = [&] (bool condition, const juce::String& what)
        {
            if (! condition)
            {
                std::cerr << "text check: " << demo.name << ": " << what << "\n";
                ok = false;
            }
        };

        ++graphs;
        boxes += (int) root.voiceBoxes.size();
        const auto text = gallium::serializeGraphToText (root);
        expect (! text.contains ("99999999"), "its text says a number like 0.7 the long way: " + text.substring (text.indexOf ("99999999") - 60).substring (0, 80));

        // On its own, as pasted into another project: laid out afresh.
        auto alone = gallium::parseGraphFromText (text, project.makeParseContext());
        expect (alone.success, "its text doesn't parse: " + alone.error);
        if (! alone.success)
            continue;
        expect (boxMembers (*alone.graph) == boxMembers (root), "laid out afresh, a voice box holds other nodes than before");
        expect (overlap (*alone.graph).isEmpty(), "laid out afresh, " + overlap (*alone.graph) + " overlap");

        // Applied to the patch it came from: no change at all.
        auto same = gallium::parseGraphFromText (text, project.makeParseContext());
        gallium::arrangeAsBefore (*same.graph, root);
        gallium::fitVoiceBoxes (*same.graph, juce::JSON::parse (text));
        expect (gallium::computeGraphSignature (*same.graph) == gallium::computeGraphSignature (root), "applying its own text changes it");

        // With one node given another name: that one finds a place, the rest stay.
        const auto oldId = root.getNodes()[root.getNodes().size() / 2]->id;
        const auto newText = text.replace ("\"" + oldId + "\"", "\"something-new\"").replace ("\"" + oldId + ".", "\"something-new.");
        auto edited = gallium::parseGraphFromText (newText, project.makeParseContext());
        expect (edited.success, "with a node renamed, it doesn't parse: " + edited.error);
        if (edited.success)
        {
            gallium::arrangeAsBefore (*edited.graph, root);
            expect (overlap (*edited.graph, { "something-new" }).isEmpty(), "a new node lands on another: " + overlap (*edited.graph, { "something-new" }));
            for (auto& n : edited.graph->getNodes())
                if (const auto* before = root.findNode (n->id))
                    expect (n->editorPosition == before->editorPosition, n->id + " moved when another node was added");

            gallium::fitVoiceBoxes (*edited.graph, juce::JSON::parse (newText));
            auto wanted = boxMembers (root);
            for (auto& ids : wanted)
                if (ids.erase (oldId) > 0)
                    ids.insert ("something-new");
            expect (boxMembers (*edited.graph) == wanted, "a new node listed in a voice box isn't in it");
        }

        // Saved with its nodes past the canvas's edge: it opens on the canvas.
        auto away = gallium::parseGraphState (gallium::serializeGraphState (root), project.makeParseContext());
        for (auto& n : away.graph->getNodes())
            n->editorPosition += { 30000.0f, -30000.0f };
        for (auto& box : away.graph->voiceBoxes)
            box.bounds += juce::Point<float> (30000.0f, -30000.0f);
        const auto back = gallium::parseGraphState (gallium::serializeGraphState (*away.graph), project.makeParseContext());
        const juce::Rectangle<float> canvas (0.0f, 0.0f, gallium::canvasWorldExtent, gallium::canvasWorldExtent);
        for (auto& n : back.graph->getNodes())
            expect (canvas.contains (gallium::roughBounds (*n)), n->id + " is off the canvas");
        expect (boxMembers (*back.graph) == boxMembers (root), "moved onto the canvas, a voice box holds other nodes than before");
    }

    if (ok)
        std::cout << graphs << " patches, " << boxes << " voice boxes\n";
    return ok && graphs > 0;
}
