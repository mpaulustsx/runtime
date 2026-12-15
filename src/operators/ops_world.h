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
            /// nearestObjects, ...) and of isKindOf: isKindOf semantics
            /// (case-insensitive) when the object's class is in the loaded
            /// config. Otherwise the object's own class name (typeOf) and
            /// "AllVehicles" match, and units (objects not created by
            /// createVehicle) also match "Man", "CAManBase" and "Land".
            /// "" and "All" match every object.
            /// </summary>
            bool is_kind_of(::sqf::runtime::runtime& runtime, const ::sqf::types::object& obj, std::string_view type);

            /// <summary>
            /// Whether the object sits in a vehicle. The world object queries
            /// (nearObjects, nearestObjects, nearEntities, ...) do not report
            /// such units on their own, only through their vehicle.
            /// </summary>
            bool is_crew(const ::sqf::types::object& obj);

            /// <summary>
            /// Forgets the pitch/bank stored by setVectorDir/Up/DirAndUp, so
            /// the object is upright again (setDir resets pitch and bank).
            /// </summary>
            void reset_orientation(::sqf::runtime::runtime& runtime, const ::sqf::types::object& obj);
        }
    }
}
