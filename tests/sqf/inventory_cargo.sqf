// Cargo of crates and vehicles (the *Cargo commands).
inv_fnc_crate = { "Box_NATO_Wps_F" createVehicle [0, 0, 0] };
[
    ["assertEqual", { [itemCargo objNull, magazineCargo objNull, weaponCargo objNull, backpackCargo objNull, getItemCargo objNull, everyContainer objNull, firstBackpack objNull, magazinesAmmoCargo objNull] }, [[], [], [], [], [[], []], [], objNull, []]],
    ["assertEqual", { private _c = call inv_fnc_crate; [itemCargo _c, magazineCargo _c, weaponCargo _c, backpackCargo _c, getItemCargo _c, getMagazineCargo _c, getWeaponCargo _c, getBackpackCargo _c] }, [[], [], [], [], [[], []], [[], []], [[], []], [[], []]]],
    ["assertEqual", {
        private _c = call inv_fnc_crate;
        _c addItemCargoGlobal ["FirstAidKit", 3];
        _c addItemCargo ["Medikit", 1];
        _c addItemCargoGlobal ["FirstAidKit", 2];
        _c addMagazineCargoGlobal ["30Rnd_65x39_caseless_mag", 2];
        _c addMagazineCargo ["HandGrenade", 1];
        _c addWeaponCargoGlobal ["arifle_MX_F", 2];
        _c addWeaponCargo ["hgun_P07_F", 1];
        _c addBackpackCargoGlobal ["B_AssaultPack_mcamo", 1];
        _c addBackpackCargo ["B_Kitbag_mcamo", 1];
        [itemCargo _c, magazineCargo _c, weaponCargo _c, backpackCargo _c]
    }, [
        ["FirstAidKit", "FirstAidKit", "FirstAidKit", "FirstAidKit", "FirstAidKit", "Medikit"],
        ["30Rnd_65x39_caseless_mag", "30Rnd_65x39_caseless_mag", "HandGrenade"],
        ["arifle_MX_F", "arifle_MX_F", "hgun_P07_F"],
        ["B_AssaultPack_mcamo", "B_Kitbag_mcamo"]
    ]],
    ["assertEqual", {
        private _c = call inv_fnc_crate;
        _c addItemCargoGlobal ["FirstAidKit", 3];
        _c addItemCargoGlobal ["Medikit", 1];
        _c addMagazineCargoGlobal ["30Rnd_65x39_caseless_mag", 2];
        _c addWeaponCargoGlobal ["arifle_MX_F", 2];
        _c addBackpackCargoGlobal ["B_AssaultPack_mcamo", 3];
        [getItemCargo _c, getMagazineCargo _c, getWeaponCargo _c, getBackpackCargo _c]
    }, [[["FirstAidKit", "Medikit"], [3, 1]], [["30Rnd_65x39_caseless_mag"], [2]], [["arifle_MX_F"], [2]], [["B_AssaultPack_mcamo"], [3]]]],
    // counts are floored, nothing happens for 0 or less
    ["assertEqual", { private _c = call inv_fnc_crate; _c addItemCargoGlobal ["FirstAidKit", 2.7]; _c addItemCargoGlobal ["Medikit", 0]; _c addMagazineCargoGlobal ["HandGrenade", -1]; [itemCargo _c, magazineCargo _c] }, [["FirstAidKit", "FirstAidKit"], []]],
    // addItemCargo stores magazines, weapons and containers as such
    ["assertEqual", {
        private _c = call inv_fnc_crate;
        _c addItemCargoGlobal ["30Rnd_65x39_caseless_mag", 1];
        _c addItemCargoGlobal ["arifle_MX_F", 1];
        _c addItemCargoGlobal ["V_PlateCarrier1_rgr", 1];
        _c addItemCargoGlobal ["U_B_CombatUniform_mcam", 1];
        [itemCargo _c, magazineCargo _c, weaponCargo _c, (everyContainer _c) apply { _x select 0 }]
    }, [["V_PlateCarrier1_rgr", "U_B_CombatUniform_mcam"], ["30Rnd_65x39_caseless_mag"], ["arifle_MX_F"], ["V_PlateCarrier1_rgr", "U_B_CombatUniform_mcam"]]],
    // magazines with their ammo, weapons with their attachments
    ["assertEqual", {
        private _c = call inv_fnc_crate;
        _c addMagazineCargoGlobal ["30Rnd_65x39_caseless_mag", 1];
        _c addMagazineAmmoCargo ["30Rnd_65x39_caseless_mag", 2, 5];
        _c addWeaponWithAttachmentsCargoGlobal [["arifle_MX_GL_F", "muzzle_snds_H", "", "optic_Aco", ["30Rnd_65x39_caseless_mag", 10], ["1Rnd_HE_Grenade_shell", 1], ""], 1];
        _c addWeaponWithAttachmentsCargo [["hgun_P07_F", "", "", "", [], [], ""], 2];
        [magazinesAmmoCargo _c, weaponsItemsCargo _c, weaponCargo _c]
    }, [
        [["30Rnd_65x39_caseless_mag", 30], ["30Rnd_65x39_caseless_mag", 5], ["30Rnd_65x39_caseless_mag", 5]],
        [["arifle_MX_GL_F", "muzzle_snds_H", "", "optic_Aco", ["30Rnd_65x39_caseless_mag", 10], ["1Rnd_HE_Grenade_shell", 1], ""], ["hgun_P07_F", "", "", "", [], [], ""], ["hgun_P07_F", "", "", "", [], [], ""]],
        ["arifle_MX_GL_F", "hgun_P07_F", "hgun_P07_F"]
    ]],
    // weaponsItemsCargo has the 7 element getUnitLoadout layout for single muzzle weapons too, so
    // destructuring it with params puts the bipod into _bipod, not into the second magazine
    ["assertEqual", {
        private _c = call inv_fnc_crate;
        _c addWeaponWithAttachmentsCargoGlobal [["arifle_MX_F", "muzzle_snds_H", "acc_pointer_IR", "optic_Aco", ["30Rnd_65x39_caseless_mag", 30], [], "bipod_01_F_blk"], 1];
        private _entry = (weaponsItemsCargo _c) select 0;
        _entry params ["_weapon", "_muzzle", "_flashlight", "_optics", "_primaryMuzzleMagazine", "_secondaryMuzzleMagazine", "_bipod"];
        [_entry, _secondaryMuzzleMagazine, _bipod]
    }, [["arifle_MX_F", "muzzle_snds_H", "acc_pointer_IR", "optic_Aco", ["30Rnd_65x39_caseless_mag", 30], [], "bipod_01_F_blk"], [], "bipod_01_F_blk"]],
    // clearing
    ["assertEqual", {
        private _c = call inv_fnc_crate;
        _c addItemCargoGlobal ["FirstAidKit", 3];
        _c addItemCargoGlobal ["V_PlateCarrier1_rgr", 1];
        _c addMagazineCargoGlobal ["30Rnd_65x39_caseless_mag", 2];
        _c addWeaponCargoGlobal ["arifle_MX_F", 2];
        _c addBackpackCargoGlobal ["B_AssaultPack_mcamo", 1];
        clearItemCargoGlobal _c;
        private _a = [itemCargo _c, count magazineCargo _c, count weaponCargo _c, count backpackCargo _c];
        clearMagazineCargoGlobal _c;
        clearWeaponCargo _c;
        private _b = [count magazineCargo _c, count weaponCargo _c, count backpackCargo _c];
        clearBackpackCargoGlobal _c;
        [_a, _b, backpackCargo _c, everyContainer _c]
    }, [[[], 2, 2, 1], [0, 0, 1], [], []]],
    ["assertEqual", {
        private _c = call inv_fnc_crate;
        _c addItemCargo ["FirstAidKit", 1];
        _c addMagazineCargo ["HandGrenade", 1];
        _c addWeaponCargo ["arifle_MX_F", 1];
        _c addBackpackCargo ["B_AssaultPack_mcamo", 1];
        clearItemCargo _c; clearMagazineCargo _c; clearWeaponCargoGlobal _c; clearBackpackCargo _c;
        [itemCargo _c, magazineCargo _c, weaponCargo _c, backpackCargo _c]
    }, [[], [], [], []]],
    // backpacks in cargo are containers with their own content
    ["assertEqual", {
        private _c = call inv_fnc_crate;
        _c addBackpackCargoGlobal ["B_AssaultPack_mcamo", 2];
        private _packs = everyBackpack _c;
        (_packs select 0) addItemCargoGlobal ["FirstAidKit", 2];
        (_packs select 1) addMagazineCargoGlobal ["HandGrenade", 1];
        [count _packs, firstBackpack _c isEqualTo (_packs select 0), itemCargo (_packs select 0), magazineCargo (_packs select 1), itemCargo _c, magazineCargo _c]
    }, [2, true, ["FirstAidKit", "FirstAidKit"], ["HandGrenade"], [], []]],
    ["assertEqual", {
        private _c = call inv_fnc_crate;
        _c addItemCargoGlobal ["V_PlateCarrier1_rgr", 1];
        private _vest = (everyContainer _c) select 0 select 1;
        _vest addMagazineCargoGlobal ["30Rnd_65x39_caseless_mag", 3];
        [isNull _vest, magazineCargo _vest, (everyContainer _c) select 0 select 1 isEqualTo _vest]
    }, [false, ["30Rnd_65x39_caseless_mag", "30Rnd_65x39_caseless_mag", "30Rnd_65x39_caseless_mag"], true]],
    // load of a crate: maximumLoad is unknown without config
    ["assertEqual", {
        private _c = call inv_fnc_crate;
        private _a = [maxLoad _c, load _c, loadAbs _c];
        private _set = _c setMaxLoad 500;
        _c addItemCargoGlobal ["FirstAidKit", 1];
        [_a, _set, maxLoad _c, load _c, _c canAdd "FirstAidKit", _c canAdd ["FirstAidKit", 1000]]
    }, [[0, 0, 0], true, 500, 0, true, true]],
    // cargo of the unit's containers vs. the unit itself
    ["assertEqual", {
        private _g = createGroup west;
        "B_Soldier_F" createUnit [[0, 0, 0], _g];
        private _u = (units _g) select 0;
        _u addBackpack "B_AssaultPack_mcamo";
        (backpackContainer _u) addItemCargoGlobal ["FirstAidKit", 1];
        [itemCargo (backpackContainer _u), backpackItems _u, itemCargo _u, everyBackpack _u isEqualTo [backpackContainer _u]]
    }, [["FirstAidKit"], ["FirstAidKit"], [], true]]
]
