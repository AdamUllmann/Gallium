#pragma once

/** gallium-render --update-check: what Gallium makes of the latest release's
    page, and when it asks for it and says so (Source/Editor/UpdateChecker.h).
    Nothing goes online. Prints what's wrong; true if nothing is. */
bool checkUpdates();
