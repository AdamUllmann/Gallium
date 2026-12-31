#pragma once

/** gallium-render --layout-check: in every form a node has, in every built-in
    skin, nothing on it lies over anything else or sticks out, and it's as big as
    Graph/Arrange.cpp takes it to be. And no two nodes of a built-in patch or
    effect lie over each other. Prints what's wrong; true if nothing is. */
bool checkLayout();
