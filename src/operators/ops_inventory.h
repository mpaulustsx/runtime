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
        /// Unit loadouts (weapon slots with attachments and loaded
        /// magazines, uniform/vest/backpack containers, headgear, goggles,
        /// binocular and the linked item slots) and object cargo (items,
        /// magazines with ammo counts, weapons and nested containers),
        /// vehicle turret weapons/magazines and pylons.
        /// All state lives in a per-runtime side table keyed by the
        /// object's netid, so sqf::types::object itself stays untouched.
        /// </summary>
        void ops_inventory(::sqf::runtime::runtime& runtime);
    }
}
