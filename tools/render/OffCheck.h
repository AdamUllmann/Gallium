#pragma once

/** gallium-render --off-check: what every kind of node does while it's turned off,
    that turning it on again leaves no trace, and that neither clicks
    (Source/Graph/Node.h: Node::off). Prints what's wrong; true if nothing is. */
bool checkOff();
