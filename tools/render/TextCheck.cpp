#include <JuceHeader.h>

#include "TextCheck.h"
#include "Graph/Arrange.h"
#include "Graph/CanvasGeometry.h"
#include "Graph/GraphState.h"
#include "Graph/GraphText.h"
#include "Graph/NodeGraph.h"
#include "Graph/PatchLibrary.h"
#include "Graph/Project.h"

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

    /** An Oscillator's FM and Audio to MIDI need Gallium 0.1.4, but a patch that uses neither
        must still open in the versions before (docs/dev/COMPATIBILITY.md). */
    bool checkFormat7()
    {
        const auto patch = [] (const juce::String& cable, const juce::String& macros, const juce::String& property, const juce::String& nodes = {})
        {
            return R"({ "format": "gallium-project", "version": 1, "name": "t", "graphs": {}, "root": { "id": "main", "name": "t", "nodes": [
                { "id": "a", "type": "Oscillator" }, { "id": "b", "type": "Oscillator", "properties": { "volume": 0.5)" + property + R"( } },
                { "id": "out", "type": "AudioOutput" })" + nodes + R"( ],
                "connections": [ { "from": "b.Out", "to": "out.Left" })" + cable + R"( ], "macros": [)" + macros + R"(] } })";
        };
        const juce::String macro = R"({ "id": "m", "name": "m", "color": "#ffffff", "value": 0.5, "targets": [ { "node": "b", "input": "FM", "min": 0, "max": 1 } ] })";

        bool ok = true;
        const auto expect = [&ok] (const juce::String& text, int version, bool written, const char* what)
        {
            auto loaded = gallium::Project::load (text, {});
            if (! loaded.success)
            {
                std::cerr << "text check: " << what << " doesn't load: " << loaded.error << "\n";
                ok = false;
                return;
            }
            gallium::NodeGraph& root = *loaded.root;
            gallium::Project project (root);
            project.adopt (loaded);
            const auto saved = project.toUndoSnapshotText();
            if ((int) juce::JSON::parse (saved)["version"] != version || saved.contains ("\"fm\"") != written)
            {
                std::cerr << "text check: " << what << " isn't saved as format " << version << "\n";
                ok = false;
            }
        };
        expect (patch ({}, {}, {}), 4, false, "an Oscillator with nothing in FM");
        expect (patch (R"(, { "from": "a.Out", "to": "b.FM" })", {}, {}), 7, false, "a cable into FM");
        expect (patch ({}, macro, {}), 7, false, "a macro on FM");
        expect (patch ({}, {}, R"(, "fm": 0.25)"), 7, true, "a number written into FM");
        expect (patch ({}, {}, {}, R"(, { "id": "c", "type": "AudioToMidi" })"), 7, false, "an Audio to MIDI");
        return ok;
    }
}

bool checkText()
{
    bool ok = checkFormat7();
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
