#pragma once
#include <string_view>

namespace sqf
{
    namespace runtime
    {
        class runtime;
    }
    namespace types
    {
        class object;
    }

    namespace operators
    {
        /// <summary>
        /// Geometry and positions on a flat, empty headless world (terrain
        /// height 0 everywhere, no water, no roads, no terrain objects) plus
        /// core language utilities and control flow (continue, breakTo, ...).
        /// </summary>
        void ops_world(::sqf::runtime::runtime& runtime);

        namespace world
        {
            /// <summary>
            /// Type filter of the object queries (nearObjects, entities,
            /// nearestObjects, ...): isKindOf semantics (case-insensitive)
            /// when the object's class is in the loaded config, otherwise
            /// only the object's own type name matches (and "Man"/"CAManBase"
            /// match units, i.e. objects not created by createVehicle).
            /// "" and "All" match every object.
            /// </summary>
            bool is_kind_of(::sqf::runtime::runtime& runtime, const ::sqf::types::object& obj, std::string_view type);

            /// <summary>
            /// Forgets the pitch/bank stored by setVectorDir/Up/DirAndUp, so
            /// the object is upright again (setDir resets pitch and bank).
            /// </summary>
            void reset_orientation(::sqf::runtime::runtime& runtime, const ::sqf::types::object& obj);
        }
    }
}
