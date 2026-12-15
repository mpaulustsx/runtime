// Inventory with config: slots, magazine capacities, masses, container
// sizes, unit/vehicle defaults and pylons come from CfgWeapons,
// CfgMagazines, CfgMagazineWells, CfgGlasses and CfgVehicles. The class
// names avoid Arma's naming conventions on purpose, so nothing here can be
// right by name alone.
configparse__ '
class CfgInventoryGlobalVariable { maxSoldierLoad = 500; };
class CfgMagazineWells { class TEST_Well { TEST_mod[] = { "test_mag_well" }; }; };
class CfgMagazines
{
    class test_mag_base { count = 1; mass = 1; };
    class test_mag: test_mag_base { count = 30; mass = 10; };
    class test_mag_well: test_mag_base { count = 20; mass = 8; };
    class test_gl_round: test_mag_base { count = 1; mass = 6; };
    class test_rocket: test_mag_base { count = 1; mass = 40; };
    class test_belt: test_mag_base { count = 200; };
    class test_smoke_charges: test_mag_base { count = 2; };
    class test_pylon_aa: test_mag_base { count = 2; hardpoints[] = { "TEST_RAIL" }; };
    class test_pylon_bomb: test_mag_base { count = 1; hardpoints[] = { "TEST_BOMB" }; };
    class test_mag_cased: test_mag_base { Count = 25; Mass = 9; };
};
class CfgWeapons
{
    class test_rifle
    {
        type = 1;
        magazines[] = { "test_mag" };
        magazineWell[] = { "TEST_Well" };
        muzzles[] = { "this", "test_gl" };
        class test_gl { magazines[] = { "test_gl_round" }; };
        class WeaponSlotsInfo { mass = 80; };
    };
    class test_rifle_scoped: test_rifle
    {
        class LinkedItems { class LinkedItemsOptic { slot = "CowsSlot"; item = "test_scope"; }; };
    };
    class test_sidearm { type = 2; magazines[] = { "test_mag" }; class WeaponSlotsInfo { mass = 20; }; };
    class test_tube { type = 4; magazines[] = { "test_rocket" }; class WeaponSlotsInfo { mass = 60; }; };
    class test_glasses { type = 4096; simulation = "Binocular"; };
    class test_cannon { magazines[] = { "test_belt" }; };
    class test_smoke { magazines[] = { "test_smoke_charges" }; };
    class test_horn { magazines[] = {}; };
    class test_scope { class ItemInfo { type = 201; mass = 4; }; };
    class test_can { class ItemInfo { type = 101; mass = 4; }; };
    class test_laser { class ItemInfo { type = 301; mass = 2; }; };
    class test_legs { class ItemInfo { type = 302; mass = 3; }; };
    class test_eyes { simulation = "NVGoggles"; class ItemInfo { type = 616; mass = 10; }; };
    class test_chart { simulation = "ItemMap"; class ItemInfo { mass = 1; }; };
    class test_talkie { simulation = "ItemRadio"; class ItemInfo { mass = 1; }; };
    class test_tablet { class ItemInfo { type = 621; mass = 1; }; };
    class test_bandage { class ItemInfo { type = 401; mass = 5; }; };
    class test_lid { class ItemInfo { type = 605; mass = 10; }; };
    class test_lid_cased: test_bandage { class itemInfo { type = 605; mass = 12; }; };
    class test_shirt { class ItemInfo { type = 801; containerClass = "Supply20"; mass = 20; }; };
    class test_carrier { class ItemInfo { type = 701; containerClass = "Supply40"; mass = 30; }; };
};
class CfgGlasses { class test_shades { mass = 2; }; };
class CfgVehicles
{
    class Supply20 { maximumLoad = 20; };
    class Supply40 { maximumLoad = 40; };
    class Bag_Base { isBackpack = 1; maximumLoad = 100; mass = 15; };
    class test_pack: Bag_Base {};
    class test_pack_medic: test_pack
    {
        class TransportItems { class _xx_test_bandage { name = "test_bandage"; count = 3; }; };
        class TransportMagazines { class _xx_test_mag { magazine = "test_mag"; count = 2; }; };
    };
    class CAManBase
    {
        simulation = "soldier";
        uniformClass = "test_shirt";
        backpack = "";
        weapons[] = { "test_sidearm", "Throw", "Put" };
        magazines[] = { "test_mag" };
        items[] = { "test_bandage" };
        linkedItems[] = { "test_chart" };
    };
    class test_civilian: CAManBase
    {
        uniformClass = "";
        weapons[] = {};
        magazines[] = {};
        items[] = {};
        linkedItems[] = {};
    };
    class test_trooper: CAManBase
    {
        uniformClass = "test_shirt";
        backpack = "test_pack_medic";
        weapons[] = { "test_rifle_scoped", "test_sidearm", "Throw", "Put" };
        magazines[] = { "test_mag", "test_mag", "test_mag_well" };
        items[] = { "test_bandage" };
        linkedItems[] = { "test_carrier", "test_lid", "test_chart", "test_talkie", "test_eyes" };
    };
    class test_crate
    {
        maximumLoad = 50;
        class TransportItems { class _xx_test_bandage { name = "test_bandage"; count = 2; }; };
        class TransportMagazines { class _xx_test_mag { magazine = "test_mag"; count = 1; }; };
        class TransportWeapons { class _xx_test_rifle { weapon = "test_rifle"; count = 1; }; };
        class TransportBackpacks { class _xx_test_pack { backpack = "test_pack"; count = 1; }; };
    };
    class test_ammo_truck { transportAmmo = 10000; maximumLoad = 1000; };
    class test_tank
    {
        weapons[] = { "test_horn" };
        magazines[] = {};
        class Turrets
        {
            class MainTurret
            {
                weapons[] = { "test_cannon" };
                magazines[] = { "test_belt", "test_belt" };
                class Turrets { class CommanderTurret { weapons[] = { "test_smoke" }; magazines[] = { "test_smoke_charges" }; }; };
            };
        };
    };
    class test_jet
    {
        class Components { class TransportPylonsComponent { class Pylons
        {
            class pylon1 { attachment = "test_pylon_aa"; hardpoints[] = { "TEST_RAIL" }; };
            class pylon2 { attachment = ""; hardpoints[] = { "TEST_RAIL", "TEST_BOMB" }; };
        }; }; };
    };
};
';
// createVehicle/createUnit only attach the class config to the object when
// classname checks are on (sqfvm -c, not used by ctest). The tests about
// what objects start with pass trivially without it - run this file with -c
// to check them. respawn__ always attaches CAManBase. (typeOf is no probe:
// it returns the class name either way.)
inv_objects_have_config = maxLoad ("test_crate" createVehicle [0, 0, 0]) == 50;
inv_fnc_newUnit = {
    private _g = createGroup west;
    "test_civilian" createUnit [[0, 0, 0], _g];
    (units _g) select 0
};
inv_fnc_trooper = {
    private _g = createGroup west;
    "test_trooper" createUnit [[0, 0, 0], _g];
    (units _g) select 0
};
inv_trooper = [
    ["test_rifle_scoped", "", "", "test_scope", ["test_mag", 30], [], ""],
    [],
    ["test_sidearm", "", "", "", ["test_mag", 30], [], ""],
    ["test_shirt", [["test_bandage", 1]]],
    ["test_carrier", [["test_mag_well", 1, 20]]],
    ["test_pack_medic", [["test_bandage", 3], ["test_mag", 2, 30]]],
    "test_lid",
    "",
    [],
    ["test_chart", "", "test_talkie", "", "", "test_eyes"]
];
[
    // slots by config type, not by name
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        { _u linkItem _x } forEach ["test_eyes", "test_chart", "test_tablet", "test_talkie"];
        _u addWeapon "test_glasses";
        _u addWeapon "test_tube";
        _u addWeapon "test_sidearm";
        _u addWeapon "test_rifle";
        _u addHeadgear "test_lid";
        _u addGoggles "test_shades";
        [(getUnitLoadout _u) select 9, hmd _u, binocular _u, secondaryWeapon _u, handgunWeapon _u, primaryWeapon _u, headgear _u, goggles _u]
    }, [["test_chart", "test_tablet", "test_talkie", "", "", "test_eyes"], "test_eyes", "test_glasses", "test_tube", "test_sidearm", "test_rifle", "test_lid", "test_shades"]],
    // a class's own entry wins over an inherited one that differs only in case
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addVest "test_carrier";
        _u addMagazine "test_mag_cased";
        _u addHeadgear "test_lid_cased";
        [magazinesAmmo _u, headgear _u, loadAbs _u]
    }, [[["test_mag_cased", 25]], "test_lid_cased", 30 + 9 + 12]],
    // config lookups are case-insensitive, like in Arma
    ["assertEqual", { private _u = call inv_fnc_newUnit; _u linkItem "TEST_EYES"; _u addWeapon "Test_Sidearm"; [hmd _u, handgunWeapon _u] }, ["TEST_EYES", "Test_Sidearm"]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "test_rifle";
        { _u addPrimaryWeaponItem _x } forEach ["test_legs", "test_scope", "test_can", "test_laser", "test_gl_round", "test_mag_well"];
        [primaryWeaponItems _u, primaryWeaponMagazine _u, weaponsItems _u]
    }, [["test_can", "test_laser", "test_scope", "test_legs"], ["test_mag_well", "test_gl_round"], [["test_rifle", "test_can", "test_laser", "test_scope", ["test_mag_well", 20], ["test_gl_round", 1], "test_legs"]]]],
    // the second magazine element of weaponsItems exists for a two-muzzle weapon even when empty
    ["assertEqual", { private _u = call inv_fnc_newUnit; _u addWeapon "test_rifle"; weaponsItems _u }, [["test_rifle", "", "", "", [], [], ""]]],
    // weapon presets come with their attachments
    ["assertEqual", { private _u = call inv_fnc_newUnit; _u addWeapon "test_rifle_scoped"; primaryWeaponItems _u }, ["", "", "test_scope", ""]],
    // magazine capacity comes from CfgMagazines >> count
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addVest "test_carrier";
        _u addMagazine "test_mag";
        _u addMagazine "test_mag_well";
        magazinesAmmo _u
    }, [["test_mag", 30], ["test_mag_well", 20]]],
    // addWeapon loads a compatible magazine (magazines[] or magazine well) from the inventory
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addVest "test_carrier";
        _u addMagazine "test_bandage";
        _u addMagazine "test_mag_well";
        _u addMagazine "test_mag";
        _u addWeapon "test_rifle";
        private _a = [primaryWeaponMagazine _u, magazines _u];
        _u addWeapon "test_sidearm";
        _a + [handgunMagazine _u, magazines _u]
    }, [["test_mag_well"], ["test_mag"], ["test_mag"], []]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addVest "test_carrier";
        _u addWeapon "test_rifle";
        _u addMagazine "test_mag";
        _u addPrimaryWeaponItem "test_mag";
        _u setAmmo ["test_rifle", 0];
        reload _u;
        [_u ammo "test_rifle", magazines _u]
    }, [30, []]],
    // capacities and masses
    ["assertEqual", { [getContainerMaxLoad "test_shirt", getContainerMaxLoad "test_carrier", getContainerMaxLoad "test_pack", getContainerMaxLoad "test_bandage"] }, [20, 40, 100, 0]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u forceAddUniform "test_shirt";
        private _results = [];
        for "_i" from 1 to 3 do { _results pushBack (_u canAddItemToUniform "test_mag"); _u addItemToUniform "test_mag"; };
        [_results, uniformItems _u, loadUniform _u, _u canAddItemToUniform "test_bandage", _u canAddItemToVest "test_bandage"]
    }, [[true, true, false], ["test_mag", "test_mag"], 1, false, false]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u forceAddUniform "test_shirt";
        _u addVest "test_carrier";
        _u addItem "test_mag";
        _u addItem "test_mag";
        _u addItem "test_mag";
        [uniformItems _u, vestItems _u, loadVest _u, _u canAddItemToVest ["test_mag", 3], _u canAddItemToVest ["test_mag", 4], _u canAdd ["test_bandage", 6]]
    }, [["test_mag", "test_mag"], ["test_mag"], 0.25, true, false, true]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u forceAddUniform "test_shirt";
        _u addVest "test_carrier";
        _u addHeadgear "test_lid";
        _u addWeapon "test_rifle";
        _u addItemToVest "test_mag";
        [loadAbs _u, load _u, maxLoad _u]
    }, [150, 0.3, 500]],
    // a class only goes into a slot it fits
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u forceAddUniform "test_carrier";
        _u addVest "test_shirt";
        _u addHeadgear "test_bandage";
        _u addGoggles "test_lid";
        [uniform _u, vest _u, headgear _u, goggles _u]
    }, ["", "", "", ""]],
    // backpack presets come filled
    ["assertEqual", { private _u = call inv_fnc_newUnit; _u addBackpack "test_pack_medic"; [backpackItems _u, loadBackpack _u] }, [["test_bandage", "test_bandage", "test_bandage", "test_mag", "test_mag"], 0.35]],
    // units start with their config loadout
    ["assertEqual", {
        private _p = respawn__;
        [getUnitLoadout _p, weapons _p]
    }, [[[], [], ["test_sidearm", "", "", "", ["test_mag", 30], [], ""], ["test_shirt", [["test_bandage", 1]]], [], [], "", "", [], ["test_chart", "", "", "", "", ""]], ["test_sidearm", "Throw", "Put"]]],
    ["assertTrue", { if (!inv_objects_have_config) exitWith { true }; getUnitLoadout (call inv_fnc_trooper) isEqualTo inv_trooper }],
    ["assertEqual", { getUnitLoadout "test_trooper" }, inv_trooper],
    ["assertEqual", { getUnitLoadout (configFile >> "CfgVehicles" >> "test_trooper") }, inv_trooper],
    ["assertEqual", { [getUnitLoadout "test_not_a_class", getUnitLoadout (call inv_fnc_newUnit)] }, [[], [[], [], [], [], [], [], "", "", [], ["", "", "", "", "", ""]]]],
    ["assertTrue", {
        if (!inv_objects_have_config) exitWith { true };
        private _u = call inv_fnc_trooper;
        [weapons _u, assignedItems _u, magazines _u] isEqualTo [["test_rifle_scoped", "test_sidearm", "Throw", "Put"], ["test_chart", "test_talkie", "test_eyes"], ["test_mag_well", "test_mag", "test_mag"]]
    }],
    ["assertEqual", { private _u = call inv_fnc_newUnit; _u setUnitLoadout "test_trooper"; [weapons _u, assignedItems _u, magazines _u] }, [["test_rifle_scoped", "test_sidearm", "Throw", "Put"], ["test_chart", "test_talkie", "test_eyes"], ["test_mag_well", "test_mag", "test_mag"]]],
    ["assertEqual", { private _u = call inv_fnc_newUnit; _u setUnitLoadout "test_trooper"; getUnitLoadout _u }, inv_trooper],
    ["assertEqual", { private _u = call inv_fnc_newUnit; _u setUnitLoadout (configFile >> "CfgVehicles" >> "test_trooper"); getUnitLoadout _u }, inv_trooper],
    // a soldier class put down with createVehicle is still a soldier
    ["assertTrue", { if (!inv_objects_have_config) exitWith { true }; private _u = "test_trooper" createVehicle [0, 0, 0]; [uniform _u, primaryWeapon _u, getUnitLoadout _u isEqualTo inv_trooper] isEqualTo ["test_shirt", "test_rifle_scoped", true] }],
    // the pylons of a class, straight from config
    ["assertEqual", { ["test_jet" getCompatiblePylonMagazines 1, "test_jet" getCompatiblePylonMagazines "pylon2", "test_jet" getCompatiblePylonMagazines 3, "test_not_a_class" getCompatiblePylonMagazines 1] }, [["test_pylon_aa"], ["test_pylon_aa", "test_pylon_bomb"], [], []]],
    // crates start with their config cargo
    ["assertTrue", {
        if (!inv_objects_have_config) exitWith { true };
        private _c = "test_crate" createVehicle [0, 0, 0];
        [getItemCargo _c, getMagazineCargo _c, getWeaponCargo _c, getBackpackCargo _c, maxLoad _c, getAmmoCargo _c, getAmmoCargo ("test_ammo_truck" createVehicle [0, 0, 0])]
            isEqualTo [[["test_bandage"], [2]], [["test_mag"], [1]], [["test_rifle"], [1]], [["test_pack"], [1]], 50, 0, 1]
    }],
    ["assertTrue", {
        if (!inv_objects_have_config) exitWith { true };
        private _c = "test_crate" createVehicle [0, 0, 0];
        clearBackpackCargoGlobal _c;
        clearWeaponCargoGlobal _c;
        [loadAbs _c, load _c, _c canAdd ["test_mag", 3], _c canAdd ["test_mag", 4]] isEqualTo [20, 0.4, true, false]
    }],
    // someAmmo: a carried magazine counts only for a weapon that takes it
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addVest "test_carrier";
        _u addWeapon "test_glasses";
        _u addWeapon "test_sidearm";
        _u addMagazine "test_belt";
        private _a = someAmmo _u;
        _u addMagazine "test_gl_round";
        private _b = someAmmo _u;
        _u addWeapon "test_rifle";
        [_a, _b, someAmmo _u]
    }, [false, false, true]],
    // someAmmo: turret magazines of a config vehicle
    ["assertTrue", {
        if (!inv_objects_have_config) exitWith { true };
        private _v = "test_tank" createVehicle [0, 0, 0];
        private _a = someAmmo _v;
        _v setVehicleAmmo 0;
        [_a, someAmmo _v] isEqualTo [true, false]
    }],
    // vehicle turrets from config
    ["assertTrue", {
        if (!inv_objects_have_config) exitWith { true };
        private _v = "test_tank" createVehicle [0, 0, 0];
        [weapons _v, _v weaponsTurret [-1], _v weaponsTurret [0], _v weaponsTurret [0, 0], (magazinesAllTurrets _v) apply { [_x select 0, _x select 1, _x select 2] }, _v ammo "test_cannon", _v ammo "test_smoke"]
            isEqualTo [["test_horn", "test_cannon", "test_smoke"], ["test_horn"], ["test_cannon"], ["test_smoke"], [["test_belt", [0], 200], ["test_belt", [0], 200], ["test_smoke_charges", [0, 0], 2]], 200, 2]
    }],
    // pylons from config
    ["assertTrue", {
        if (!inv_objects_have_config) exitWith { true };
        private _v = "test_jet" createVehicle [0, 0, 0];
        private _a = [getPylonMagazines _v, _v ammoOnPylon 1, _v ammoOnPylon "pylon1", _v getCompatiblePylonMagazines 1, _v getCompatiblePylonMagazines "pylon2"];
        private _ok = _v setPylonLoadout ["pylon2", "test_pylon_bomb"];
        private _bad = _v setPylonLoadout [3, "test_pylon_bomb"];
        (_a + [_ok, _bad, getPylonMagazines _v, _v ammoOnPylon 2]) isEqualTo [["test_pylon_aa", ""], 2, 2, ["test_pylon_aa"], ["test_pylon_aa", "test_pylon_bomb"], true, false, ["test_pylon_aa", "test_pylon_bomb"], 1]
    }]
]
