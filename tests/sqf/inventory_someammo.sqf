// someAmmo (ops_inventory.cpp): whether a weapon of the unit or vehicle has
// ammunition left. Without config the magazines a weapon takes are
// unknown, so any magazine with ammo is taken to fit; the config side
// (which magazine fits which weapon) is in inventory_config.sqf.
inv_fnc_someAmmoUnit = {
    private _u = (createGroup west) createUnit ["B_Soldier_F", [0, 0, 0], [], 0, "NONE"];
    _u forceAddUniform "U_B_CombatUniform_mcam";
    _u addVest "V_PlateCarrier1_rgr";
    _u
};
[
    ["assertEqual", ["someAmmo objNull", { someAmmo objNull }], false],
    ["assertEqual", ["a unit without weapons or magazines has none", { someAmmo (call inv_fnc_someAmmoUnit) }], false],
    ["assertEqual", ["magazines without a weapon to fire them are not ammo", {
        private _u = call inv_fnc_someAmmoUnit;
        _u addMagazine "30Rnd_65x39_caseless_mag";
        someAmmo _u
    }], false],
    ["assertEqual", ["a loaded weapon has ammo", {
        private _u = call inv_fnc_someAmmoUnit;
        _u addWeapon "arifle_MX_F";
        _u addPrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        [primaryWeaponMagazine _u, magazines _u, someAmmo _u]
    }], [["30Rnd_65x39_caseless_mag"], [], true]],
    ["assertEqual", ["an empty loaded magazine is no ammo", {
        private _u = call inv_fnc_someAmmoUnit;
        _u addWeapon "arifle_MX_F";
        _u addPrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        _u setAmmo [primaryWeapon _u, 0];
        someAmmo _u
    }], false],
    ["assertEqual", ["a carried magazine for an empty weapon is ammo", {
        private _u = call inv_fnc_someAmmoUnit;
        _u addWeapon "arifle_MX_F";
        _u addPrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        _u setAmmo [primaryWeapon _u, 0];
        _u addMagazine "30Rnd_65x39_caseless_mag";
        someAmmo _u
    }], true],
    ["assertEqual", ["an empty carried magazine is no ammo", {
        private _u = call inv_fnc_someAmmoUnit;
        _u addWeapon "arifle_MX_F";
        _u addMagazine ["30Rnd_65x39_caseless_mag", 0];
        [count magazinesAmmoFull [_u, true], someAmmo _u]
    }], [1, false]],
    ["assertEqual", ["a carried magazine counts for an unloaded weapon", {
        private _u = call inv_fnc_someAmmoUnit;
        _u addWeapon "hgun_P07_F";
        _u addMagazine "16Rnd_9x21_Mag";
        [handgunMagazine _u, someAmmo _u]
    }], [[], true]],
    ["assertEqual", ["removing every magazine leaves no ammo", {
        private _u = call inv_fnc_someAmmoUnit;
        _u addWeapon "arifle_MX_F";
        _u addPrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        _u addMagazine "30Rnd_65x39_caseless_mag";
        _u removePrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        _u removeMagazines "30Rnd_65x39_caseless_mag";
        [primaryWeaponMagazine _u, magazines _u, someAmmo _u]
    }], [[], [], false]],

    // ---- vehicles
    ["assertEqual", ["a vehicle without weapons has none", {
        private _v = "B_Heli_Light_01_dynamicLoadout_F" createVehicle [0, 0, 0];
        _v addMagazineTurret ["100Rnd_127x99_mag", [-1]];
        someAmmo _v
    }], false],
    ["assertEqual", ["a turret weapon with a magazine has ammo", {
        private _v = "B_Heli_Light_01_dynamicLoadout_F" createVehicle [0, 0, 0];
        _v addWeaponTurret ["HMG_127", [-1]];
        _v addMagazineTurret ["100Rnd_127x99_mag", [-1]];
        [count (weapons _v) > 0, someAmmo _v]
    }], [true, true]],
    ["assertEqual", ["setVehicleAmmo 0 empties it (the air maintenance check)", {
        private _v = "B_Heli_Light_01_dynamicLoadout_F" createVehicle [0, 0, 0];
        _v addWeaponTurret ["HMG_127", [-1]];
        _v addMagazineTurret ["100Rnd_127x99_mag", [-1]];
        _v setVehicleAmmo 0;
        count (weapons _v) > 0 && {!(someAmmo _v)}
    }], true],
    ["assertEqual", ["rearming brings the ammo back", {
        private _v = "B_Heli_Light_01_dynamicLoadout_F" createVehicle [0, 0, 0];
        _v addWeaponTurret ["HMG_127", [-1]];
        _v addMagazineTurret ["100Rnd_127x99_mag", [-1]];
        _v setVehicleAmmo 0;
        _v setVehicleAmmo 1;
        someAmmo _v
    }], true],
    ["assertEqual", ["cargo magazines are not the vehicle's ammo", {
        private _v = "B_Heli_Light_01_dynamicLoadout_F" createVehicle [0, 0, 0];
        _v addWeaponTurret ["HMG_127", [-1]];
        _v addMagazineCargo ["100Rnd_127x99_mag", 5];
        someAmmo _v
    }], false]
]
