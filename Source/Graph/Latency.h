#pragma once

#include "NodeGraph.h"

namespace gallium
{

/**
    How late what a patch plays is, in ms. The host is told, and starts the
    track that much earlier so that it's in time with the others.

    Only a graph can say so ("latency" in its JSON: NodeGraph::latency), such as
    the Pitch Correction effect's, which has to hear a note before it can tune it.
    Nothing's guessed from the delays in a patch: most of those are there to be
    heard. One inside another, or after another, adds to it. Beside each other,
    the latest counts.

    One that's bypassed isn't late.
*/
double latencyOf (const NodeGraph& graph);

/** The longest there is, in ms. */
inline constexpr double maxLatency = 1000.0;

} // namespace gallium
