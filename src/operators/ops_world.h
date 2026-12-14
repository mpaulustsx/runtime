#pragma once

namespace sqf
{
    namespace runtime
    {
        class runtime;
    }

    namespace operators
    {
        /// <summary>
        /// Geometry and positions on a flat, empty headless world (terrain
        /// height 0 everywhere, no water, no roads, no terrain objects) plus
        /// core language utilities and control flow (continue, breakTo, ...).
        /// </summary>
        void ops_world(::sqf::runtime::runtime& runtime);
    }
}
