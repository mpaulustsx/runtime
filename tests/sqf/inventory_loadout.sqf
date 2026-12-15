// Unit loadouts: an Arsenal-export style script (the shape mission loadout
// files have) and getUnitLoadout/setUnitLoadout in Arma's 10 element layout.
// No CfgWeapons/CfgVehicles are loaded here, so slots come from class names.
inv_fnc_newUnit = {
    private _g = createGroup west;
    "B_Soldier_F" createUnit [[0, 0, 0], _g];
    (units _g) select 0
};
inv_fnc_rifleman = {
    params ["_u"];
    removeAllWeapons _u;
    removeAllItems _u;
    removeAllAssignedItems _u;
    removeUniform _u;
    removeVest _u;
    removeBackpack _u;
    removeHeadgear _u;
    removeGoggles _u;

    _u addHeadgear "H_HelmetB";
    _u addGoggles "G_Combat";
    _u forceAddUniform "U_B_CombatUniform_mcam";
    _u addVest "V_PlateCarrier1_rgr";
    _u addBackpack "B_AssaultPack_mcamo";

    _u addWeapon "arifle_MX_GL_F";
    _u addPrimaryWeaponItem "muzzle_snds_H";
    _u addPrimaryWeaponItem "acc_pointer_IR";
    _u addPrimaryWeaponItem "optic_Hamr";
    _u addPrimaryWeaponItem "bipod_01_F_snd";
    _u addPrimaryWeaponItem "30Rnd_65x39_caseless_mag";
    _u addPrimaryWeaponItem "1Rnd_HE_Grenade_shell";
    _u addWeapon "launch_NLAW_F";
    _u addSecondaryWeaponItem "NLAW_F";
    _u addWeapon "hgun_P07_F";
    _u addHandgunItem "muzzle_snds_L";
    _u addHandgunItem "16Rnd_9x21_Mag";

    for "_i" from 1 to 2 do { _u addItemToUniform "FirstAidKit"; };
    _u addItemToUniform "16Rnd_9x21_Mag";
    for "_i" from 1 to 3 do { _u addItemToVest "30Rnd_65x39_caseless_mag"; };
    for "_i" from 1 to 2 do { _u addItemToVest "HandGrenade"; };
    _u addItemToVest "SmokeShell";
    for "_i" from 1 to 4 do { _u addItemToBackpack "1Rnd_HE_Grenade_shell"; };
    _u addItemToBackpack "NLAW_F";
    _u addItemToBackpack "Medikit";

    _u linkItem "ItemMap";
    _u linkItem "ItemCompass";
    _u linkItem "ItemWatch";
    _u linkItem "ItemRadio";
    _u linkItem "ItemGPS";
    _u linkItem "NVGoggles";
    _u addWeapon "Rangefinder";
    _u
};
inv_rifleman = [
    ["arifle_MX_GL_F", "muzzle_snds_H", "acc_pointer_IR", "optic_Hamr", ["30Rnd_65x39_caseless_mag", 30], ["1Rnd_HE_Grenade_shell", 1], "bipod_01_F_snd"],
    ["launch_NLAW_F", "", "", "", ["NLAW_F", 1], [], ""],
    ["hgun_P07_F", "muzzle_snds_L", "", "", ["16Rnd_9x21_Mag", 16], [], ""],
    ["U_B_CombatUniform_mcam", [["FirstAidKit", 2], ["16Rnd_9x21_Mag", 1, 16]]],
    ["V_PlateCarrier1_rgr", [["30Rnd_65x39_caseless_mag", 3, 30], ["HandGrenade", 2, 1], ["SmokeShell", 1, 1]]],
    ["B_AssaultPack_mcamo", [["Medikit", 1], ["1Rnd_HE_Grenade_shell", 4, 1], ["NLAW_F", 1, 1]]],
    "H_HelmetB",
    "G_Combat",
    ["Rangefinder", "", "", "", [], [], ""],
    ["ItemMap", "ItemGPS", "ItemRadio", "ItemCompass", "ItemWatch", "NVGoggles"]
];
inv_empty = [[], [], [], [], [], [], "", "", [], ["", "", "", "", "", ""]];
[
    ["assertEqual", { getUnitLoadout (call inv_fnc_newUnit) }, inv_empty],
    ["assertEqual", { getUnitLoadout objNull }, []],
    ["assertEqual", { getUnitLoadout ((call inv_fnc_newUnit) call inv_fnc_rifleman) }, inv_rifleman],
    ["assertEqual", {
        private _u = (call inv_fnc_newUnit) call inv_fnc_rifleman;
        [primaryWeapon _u, secondaryWeapon _u, handgunWeapon _u, uniform _u, vest _u, backpack _u, headgear _u, goggles _u, hmd _u, binocular _u]
    }, ["arifle_MX_GL_F", "launch_NLAW_F", "hgun_P07_F", "U_B_CombatUniform_mcam", "V_PlateCarrier1_rgr", "B_AssaultPack_mcamo", "H_HelmetB", "G_Combat", "NVGoggles", "Rangefinder"]],
    ["assertEqual", {
        private _u = (call inv_fnc_newUnit) call inv_fnc_rifleman;
        [weapons _u, assignedItems _u, primaryWeaponItems _u, handgunItems _u, primaryWeaponMagazine _u]
    }, [
        ["arifle_MX_GL_F", "launch_NLAW_F", "hgun_P07_F", "Rangefinder"],
        ["ItemMap", "ItemCompass", "ItemWatch", "ItemRadio", "ItemGPS", "NVGoggles", "Rangefinder"],
        ["muzzle_snds_H", "acc_pointer_IR", "optic_Hamr", "bipod_01_F_snd"],
        ["muzzle_snds_L", "", "", ""],
        ["30Rnd_65x39_caseless_mag", "1Rnd_HE_Grenade_shell"]
    ]],
    // Running the loadout script again starts from a clean unit (remove*)
    ["assertEqual", { getUnitLoadout (((call inv_fnc_newUnit) call inv_fnc_rifleman) call inv_fnc_rifleman) }, inv_rifleman],
    // setUnitLoadout/getUnitLoadout round trip
    ["assertEqual", { private _u = call inv_fnc_newUnit; _u setUnitLoadout inv_rifleman; getUnitLoadout _u }, inv_rifleman],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u setUnitLoadout getUnitLoadout ((call inv_fnc_newUnit) call inv_fnc_rifleman);
        [getUnitLoadout _u, uniformItems _u, vestItems _u, backpackItems _u]
    }, [inv_rifleman, ["FirstAidKit", "FirstAidKit", "16Rnd_9x21_Mag"], ["30Rnd_65x39_caseless_mag", "30Rnd_65x39_caseless_mag", "30Rnd_65x39_caseless_mag", "HandGrenade", "HandGrenade", "SmokeShell"], ["Medikit", "1Rnd_HE_Grenade_shell", "1Rnd_HE_Grenade_shell", "1Rnd_HE_Grenade_shell", "1Rnd_HE_Grenade_shell", "NLAW_F"]]],
    // [] and "" empty a slot, everything else is replaced
    ["assertEqual", { private _u = (call inv_fnc_newUnit) call inv_fnc_rifleman; _u setUnitLoadout inv_empty; getUnitLoadout _u }, inv_empty],
    ["assertEqual", {
        private _u = (call inv_fnc_newUnit) call inv_fnc_rifleman;
        _u setUnitLoadout [[], [], [], ["U_B_CombatUniform_mcam", [["FirstAidKit", 1]]], [], [], "H_Cap_red", "", [], ["ItemMap", "", "", "", "", ""]];
        [getUnitLoadout _u, items _u, magazines _u, weapons _u]
    }, [[[], [], [], ["U_B_CombatUniform_mcam", [["FirstAidKit", 1]]], [], [], "H_Cap_red", "", [], ["ItemMap", "", "", "", "", ""]], ["FirstAidKit"], [], []]],
    // nil elements keep what the unit has
    ["assertEqual", {
        private _u = (call inv_fnc_newUnit) call inv_fnc_rifleman;
        _u setUnitLoadout [nil, nil, nil, nil, nil, nil, "H_Cap_red", nil, nil, nil];
        private _expected = +inv_rifleman;
        _expected set [6, "H_Cap_red"];
        getUnitLoadout _u isEqualTo _expected
    }, true],
    // partially used magazines, refilled by [loadout, true]
    ["assertEqual", {
        private _l = +inv_rifleman;
        _l set [0, ["arifle_MX_F", "", "", "", ["30Rnd_65x39_caseless_mag", 7], [], ""]];
        _l set [4, ["V_PlateCarrier1_rgr", [["30Rnd_65x39_caseless_mag", 2, 11]]]];
        private _u = call inv_fnc_newUnit;
        _u setUnitLoadout _l;
        private _partial = [(getUnitLoadout _u) select 0, (getUnitLoadout _u) select 4];
        _u setUnitLoadout [_l, true];
        [_partial, (getUnitLoadout _u) select 0, (getUnitLoadout _u) select 4]
    }, [
        [["arifle_MX_F", "", "", "", ["30Rnd_65x39_caseless_mag", 7], [], ""], ["V_PlateCarrier1_rgr", [["30Rnd_65x39_caseless_mag", 2, 11]]]],
        ["arifle_MX_F", "", "", "", ["30Rnd_65x39_caseless_mag", 30], [], ""],
        ["V_PlateCarrier1_rgr", [["30Rnd_65x39_caseless_mag", 2, 30]]]
    ]],
    ["assertEqual", {
        private _u = (call inv_fnc_newUnit) call inv_fnc_rifleman;
        _u setAmmo ["arifle_MX_GL_F", 3];
        [((getUnitLoadout _u) select 0) select 4, ((getUnitLoadout [_u, true]) select 0) select 4]
    }, [["30Rnd_65x39_caseless_mag", 3], ["30Rnd_65x39_caseless_mag", 30]]],
    // weapons stored in a container: [[weapon, ...], count]
    ["assertEqual", {
        private _l = +inv_empty;
        _l set [5, ["B_Carryall_khk", [["Toolkit", 1], ["30Rnd_65x39_caseless_mag", 2, 30], [["arifle_MX_F", "", "", "optic_Aco", ["30Rnd_65x39_caseless_mag", 30], [], ""], 1], [["launch_NLAW_F", "", "", "", [], [], ""], 2]]]];
        private _u = call inv_fnc_newUnit;
        _u setUnitLoadout _l;
        [getUnitLoadout _u isEqualTo _l, backpackItems _u, weapons _u]
    }, [true, ["Toolkit", "arifle_MX_F", "launch_NLAW_F", "launch_NLAW_F", "30Rnd_65x39_caseless_mag", "30Rnd_65x39_caseless_mag"], []]],
    // containers stored in a container: [container, isBackpack], one entry each (the BIKI example)
    ["assertEqual", {
        private _l = +inv_empty;
        _l set [5, ["B_Carryall_ocamo", [["B_Carryall_khk", true], ["rhs_sidor", true], ["U_B_CombatUniform_mcam", false], ["U_B_CombatUniform_mcam", false]]]];
        private _u = call inv_fnc_newUnit;
        _u setUnitLoadout _l;
        private _bc = backpackContainer _u;
        [backpackCargo _bc, itemCargo _bc, (everyContainer _bc) apply { _x select 0 }, (getUnitLoadout _u) select 5]
    }, [
        ["B_Carryall_khk", "rhs_sidor"],
        ["U_B_CombatUniform_mcam", "U_B_CombatUniform_mcam"],
        ["B_Carryall_khk", "rhs_sidor", "U_B_CombatUniform_mcam", "U_B_CombatUniform_mcam"],
        ["B_Carryall_ocamo", [["B_Carryall_khk", true], ["rhs_sidor", true], ["U_B_CombatUniform_mcam", false], ["U_B_CombatUniform_mcam", false]]]
    ]],
    // containers added to a worn container come out the same way, after the items
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addBackpack "B_Carryall_ocamo";
        (backpackContainer _u) addItemCargoGlobal ["FirstAidKit", 2];
        (backpackContainer _u) addBackpackCargoGlobal ["B_AssaultPack_mcamo", 1];
        (backpackContainer _u) addItemCargoGlobal ["V_PlateCarrier1_rgr", 1];
        (backpackContainer _u) addMagazineCargoGlobal ["30Rnd_65x39_caseless_mag", 1];
        (getUnitLoadout _u) select 5
    }, ["B_Carryall_ocamo", [["FirstAidKit", 2], ["B_AssaultPack_mcamo", true], ["V_PlateCarrier1_rgr", false], ["30Rnd_65x39_caseless_mag", 1, 30]]]],
    // a loadout picked at random from a list, the way mission scripts do it
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u forceAddUniform selectRandom ["U_I_CombatUniform", "U_I_CombatUniform_shortsleeve"];
        _u addVest selectRandom ["V_PlateCarrierIA1_dgtl", "V_PlateCarrierIA2_dgtl"];
        private _guns = [["arifle_Mk20_F", "30Rnd_556x45_Stanag"], ["arifle_TRG21_F", "30Rnd_556x45_Stanag_Tracer_Red"]];
        (selectRandom _guns) params ["_gun", "_ammo"];
        _u addWeapon _gun;
        _u addPrimaryWeaponItem _ammo;
        for "_i" from 1 to 4 do { _u addItemToVest _ammo; };
        private _l = getUnitLoadout _u;
        [
            (_l select 3 select 0) in ["U_I_CombatUniform", "U_I_CombatUniform_shortsleeve"],
            (_l select 4 select 0) in ["V_PlateCarrierIA1_dgtl", "V_PlateCarrierIA2_dgtl"],
            [_l select 0 select 0, _l select 0 select 4 select 0] in _guns,
            _l select 4 select 1 isEqualTo [[_ammo, 4, 30]]
        ]
    }, [true, true, true, true]]
]
