#pragma once

namespace sqf::runtime { class runtime; }

namespace sqf::operators
{
    // Headless DISPLAY/CONTROL support: displays, dialogs, controls and
    // their state, list/tree controls, map controls, titles and the
    // documented no-op UI commands (drawing, sound, camera effects).
    void ops_ui(::sqf::runtime::runtime& runtime);
}
