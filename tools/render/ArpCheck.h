#pragma once

/** gallium-render --arp-check: which notes an Arpeggiator plays, and exactly
    when (Source/Nodes/ArpeggiatorNode.h), with a host that plays, stops,
    loops and jumps. Prints what's wrong; true if nothing is. */
bool checkArpeggiator();
