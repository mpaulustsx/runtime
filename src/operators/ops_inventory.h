#pragma once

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
        /// Unit loadouts (weapon slots with attachments and loaded
        /// magazines, uniform/vest/backpack containers, headgear, goggles,
        /// binocular and the linked item slots) and object cargo (items,
        /// magazines with ammo counts, weapons and nested containers),
        /// vehicle turret weapons/magazines and pylons.
        /// All state lives in a per-runtime side table keyed by the
        /// object's netid, so sqf::types::object itself stays untouched.
        /// </summary>
        void ops_inventory(::sqf::runtime::runtime& runtime);

        namespace inventory
        {
            /// <summary>
            /// Called by deleteVehicle: drops the object's inventory state
            /// and deletes its container objects (uniformContainer,
            /// vestContainer, backpackContainer, everyContainer handles),
            /// which go with the object as in Arma.
            /// </summary>
            void object_deleted(::sqf::runtime::runtime& runtime, const ::sqf::types::object& obj);
        }
    }
}
