#include <JuceHeader.h>

#include "MacroCheck.h"
#include "Editor/MacroToolbar.h"
#include "Graph/GraphText.h"
#include "Graph/NodeGraph.h"
#include "Graph/NodeTypes.h"
#include "Nodes/OscillatorNode.h"

#include <iostream>

bool checkMacros()
{
    using gallium::InputSourceMode;

    bool ok = true;
    int inputs = 0, signalInputs = 0;

    for (int t = 0; t < (int) gallium::NodeType::subgraph; ++t)
    {
        const auto type = (gallium::NodeType) t;
        gallium::NodeGraph graph;
        graph.addNode (gallium::createNode (type, "n"));
        if (auto* osc = dynamic_cast<gallium::OscillatorNode*> (graph.findNode ("n"))) // each has an input
            osc->setWarps ({ gallium::Warps::Mode::bend, gallium::Warps::Mode::sync, gallium::Warps::Mode::mirror, gallium::Warps::Mode::steps });

        const auto addMacro = [&graph]
        {
            auto macro = std::make_shared<gallium::Macro>();
            macro->id = "m";
            macro->name = "M";
            macro->value = 0.25f;
            graph.addMacro (macro);
        };
        addMacro();

        for (int i = 0; i < (int) graph.findNode ("n")->inputs.size(); ++i)
        {
            auto& in = *graph.findNode ("n")->inputs[(size_t) i];
            if (in.acceptsMidi)
                continue;

            const auto expect = [&] (bool condition, const juce::String& what)
            {
                if (! condition)
                {
                    std::cerr << "macros check: " << gallium::nodeTypeToString (type) << "'s " << in.name << ": " << what << "\n";
                    ok = false;
                }
            };
            ++inputs;
            signalInputs += in.signalOnly ? 1 : 0;

            // A quarter of the way from 2 to 6: 3, and that's what's saved.
            const float own = in.constantValue.load();
            const float kept = in.signalOnly ? own : 3.0f;
            const auto isKept = [&] { return in.mode.load() == InputSourceMode::constant && in.macroSource.load() == nullptr
                                             && juce::approximatelyEqual (in.constantValue.load(), kept); };

            graph.attachMacroToPort ("m", "n", i, 2.0f, 6.0f);
            in.prepare (16);
            gallium::BlockContext ctx;
            ctx.numSamples = 16;
            expect (juce::approximatelyEqual (in.resolve (ctx)[15], 3.0f), "a macro doesn't turn it");

            const auto again = gallium::parseGraphFromText (gallium::serializeGraphToText (graph), {});
            const auto* reopened = again.success ? again.graph->findNode ("n") : nullptr;
            expect (reopened != nullptr && reopened->inputs[(size_t) i]->mode.load() == InputSourceMode::macro
                        && juce::approximatelyEqual (reopened->inputs[(size_t) i]->macroRangeMax.load(), 6.0f),
                    "its macro isn't there after saving and reopening");

            in.releaseMacro();
            expect (isKept(), "taken off its macro, it's at " + juce::String (in.constantValue.load()) + ", not " + juce::String (kept));

            in.constantValue = own;
            graph.attachMacroToPort ("m", "n", i, 2.0f, 6.0f);
            graph.removeMacro ("m");
            expect (isKept(), "its macro deleted, it's at " + juce::String (in.constantValue.load()) + ", not " + juce::String (kept));

            in.constantValue = own;
            addMacro();
        }
    }

    if (inputs < 30 || signalInputs < 8)
    {
        std::cerr << "macros check: found only " << inputs << " inputs, " << signalInputs << " of them for signals\n";
        ok = false;
    }
    // One that's waiting to be linked, and then deleted, isn't any more.
    {
        gallium::NodeGraph graph;
        gallium::editor::MacroLinkController links;
        gallium::editor::MacroToolbar toolbar (graph, links, nullptr);
        auto* kept = toolbar.addMacro();
        auto* gone = toolbar.addMacro();
        links.setArmedMacro (kept);
        toolbar.deleteMacroConfirmed (juce::String (gone->id));
        const bool stillWaits = links.getArmedMacro() == kept;
        toolbar.deleteMacroConfirmed (juce::String (kept->id));
        if (! stillWaits || links.getArmedMacro() != nullptr)
        {
            std::cerr << "macros check: a macro that's deleted while it's waiting to be linked can still be linked\n";
            ok = false;
        }
    }

    return ok;
}
