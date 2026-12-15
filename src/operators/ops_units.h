#pragma once
#include "../runtime/value.h"

#include <memory>
#include <string>

namespace sqf
{
    namespace runtime
    {
        class runtime;
    }
    namespace types
    {
        class object;
        class group;
    }
    namespace operators
    {
        /// <summary>
        /// Units, groups, AI orders, vehicles/crew, waypoints, triggers,
        /// simulation/visibility state and mission/session queries.
        /// All per-object/per-group state lives in a side table keyed by netid
        /// (see ops_units.cpp), not in object.h/group.h.
        /// </summary>
        void ops_units(sqf::runtime::runtime& runtime);

        /// <summary>
        /// Hooks for the pre-existing object/group ops in ops_object.cpp, so they
        /// stay consistent with the state ops_units.cpp keeps.
        /// </summary>
        namespace units
        {
            /// <summary>
            /// Name of the hidden frame variable remoteExec/remoteExecCall put on the frame
            /// they push. It is not a valid SQF identifier, so scripts can never read or
            /// shadow it; isRemoteExecuted/remoteExecutedOwner look for it on the call stack.
            /// </summary>
            inline constexpr const char* remote_exec_marker = "%sqfvm%remoteexecuted";

            /// <summary>
            /// Moves unit into grp (removing it from its previous group, re-electing
            /// that group's leader if needed). grp may be null, which leaves the unit groupless.
            /// </summary>
            void join_group(sqf::runtime::runtime& runtime, const std::shared_ptr<sqf::types::object>& unit, const std::shared_ptr<sqf::types::group>& grp);

            /// <summary>
            /// Called by createUnit for a freshly created unit.
            /// </summary>
            void on_unit_created(sqf::runtime::runtime& runtime, const std::shared_ptr<sqf::types::object>& unit, const std::shared_ptr<sqf::types::group>& grp, float skill, const std::string& rank);

            /// <summary>
            /// Called by createAgent: agents are listed by agents and excluded from allUnits.
            /// </summary>
            void mark_agent(sqf::runtime::runtime& runtime, const std::shared_ptr<sqf::types::object>& agent);
            bool is_agent(sqf::runtime::runtime& runtime, const sqf::types::object& obj);

            /// <summary>
            /// side for an object: group side for living units (civilian when captive or
            /// dead), effective commander's side for crewed vehicles, civilian for empty ones.
            /// </summary>
            sqf::runtime::value side_of(sqf::runtime::runtime& runtime, sqf::runtime::value::cref obj);

            /// <summary>
            /// unit disableAI "feature" with feature names normalized the way enableAI/checkAIFeature read them.
            /// </summary>
            sqf::runtime::value disable_ai(sqf::runtime::runtime& runtime, sqf::runtime::value::cref left, sqf::runtime::value::cref right);

            /// <summary>
            /// owner of an object (2 - the one machine - unless setOwner changed it).
            /// </summary>
            float owner_of(sqf::runtime::runtime& runtime, const sqf::types::object& obj);

            /// <summary>
            /// Called by every setDamage form after it set the overall damage:
            /// setDamage overrides the individual hitpoint damage, so every
            /// hitpoint takes the new value (setDamage 0 is a full repair).
            /// </summary>
            void on_damage_set(sqf::runtime::runtime& runtime, sqf::types::object& obj);
        }
    }
}
