// Weapons, attachments and magazines of units.
inv_fnc_newUnit = {
    private _g = createGroup west;
    "B_Soldier_F" createUnit [[0, 0, 0], _g];
    private _u = (units _g) select 0;
    _u forceAddUniform "U_B_CombatUniform_mcam";
    _u addVest "V_PlateCarrier1_rgr";
    _u
};
[
    ["assertEqual", { [primaryWeapon objNull, handgunWeapon objNull, weapons objNull, primaryWeaponItems objNull, weaponsItems objNull, magazines objNull, magazinesAmmoFull objNull, currentWeapon objNull, currentMagazine objNull] }, ["", "", [], [], [], [], [], "", ""]],
    // a weapon goes into its slot, replacing what was there
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "arifle_MX_F";
        private _first = primaryWeapon _u;
        _u addWeapon "arifle_Katiba_F";
        _u addWeapon "launch_RPG32_F";
        _u addWeapon "hgun_Rook40_F";
        _u addWeapon "Binocular";
        [_first, primaryWeapon _u, secondaryWeapon _u, handgunWeapon _u, binocular _u, weapons _u]
    }, ["arifle_MX_F", "arifle_Katiba_F", "launch_RPG32_F", "hgun_Rook40_F", "Binocular", ["arifle_Katiba_F", "launch_RPG32_F", "hgun_Rook40_F", "Binocular"]]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeaponGlobal "SMG_01_F";
        _u addWeapon "hgun_PDW2000_F";
        _u addWeapon "LMG_Mk200_F";
        _u addWeapon "srifle_EBR_F";
        [primaryWeapon _u, handgunWeapon _u]
    }, ["srifle_EBR_F", ""]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "arifle_MX_F";
        _u addWeapon "hgun_P07_F";
        _u removeWeapon "arifle_MX_F";
        _u removeWeaponGlobal "hgun_P07_F";
        _u removeWeapon "launch_NLAW_F";
        [primaryWeapon _u, handgunWeapon _u, weapons _u]
    }, ["", "", []]],
    // attachments and loaded magazines
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "arifle_MX_GL_F";
        { _u addPrimaryWeaponItem _x } forEach ["optic_Aco", "acc_flashlight", "muzzle_snds_H", "bipod_01_F_blk", "30Rnd_65x39_caseless_mag", "1Rnd_Smoke_Grenade_shell"];
        _u addWeapon "launch_RPG7_F";
        _u addSecondaryWeaponItem "RPG7_F";
        _u addWeapon "hgun_ACPC2_F";
        _u addHandgunItem "acc_flashlight_pistol";
        _u addHandgunItem "9Rnd_45ACP_Mag";
        [primaryWeaponItems _u, primaryWeaponMagazine _u, secondaryWeaponItems _u, secondaryWeaponMagazine _u, handgunItems _u, handgunMagazine _u]
    }, [["muzzle_snds_H", "acc_flashlight", "optic_Aco", "bipod_01_F_blk"], ["30Rnd_65x39_caseless_mag", "1Rnd_Smoke_Grenade_shell"], ["", "", "", ""], ["RPG7_F"], ["", "acc_flashlight_pistol", "", ""], ["9Rnd_45ACP_Mag"]]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "arifle_MX_F";
        _u addPrimaryWeaponItem "optic_Aco";
        _u addPrimaryWeaponItem "optic_Hamr";
        _u addPrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        _u removePrimaryWeaponItem "optic_Hamr";
        private _a = primaryWeaponItems _u;
        _u removePrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        [_a, primaryWeaponMagazine _u]
    }, [["", "", "", ""], []]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "hgun_P07_F";
        _u addHandgunItem "muzzle_snds_L";
        _u addHandgunItem "16Rnd_9x21_Mag";
        removeAllHandgunItems _u;
        [handgunWeapon _u, handgunItems _u, handgunMagazine _u]
    }, ["hgun_P07_F", ["", "", "", ""], []]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "arifle_MX_F";
        _u addPrimaryWeaponItem "optic_Aco";
        _u addPrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        _u addWeapon "launch_RPG7_F";
        _u addSecondaryWeaponItem "rhs_acc_pgo7v3";
        _u addSecondaryWeaponItem "RPG7_F";
        _u addWeapon "hgun_P07_F";
        _u addHandgunItem "muzzle_snds_L";
        _u addWeapon "Laserdesignator";
        _u addBinocularItem "Laserbatteries";
        private _before = [binocularItems _u, secondaryWeaponItems _u];
        _u removeSecondaryWeaponItem "RPG7_F";
        _u removeHandgunItem "muzzle_snds_L";
        _u removeBinocularItem "Laserbatteries";
        private _after = [secondaryWeaponMagazine _u, handgunItems _u, binocularMagazine _u];
        removeAllPrimaryWeaponItems _u;
        removeAllSecondaryWeaponItems _u;
        removeAllBinocularItems _u;
        [_before, _after, primaryWeaponItems _u, primaryWeaponMagazine _u, secondaryWeaponItems _u, weapons _u]
    }, [
        [["", "", "", ""], ["", "", "rhs_acc_pgo7v3", ""]],
        [[], ["", "", "", ""], []],
        ["", "", "", ""], [], ["", "", "", ""],
        ["arifle_MX_F", "launch_RPG7_F", "hgun_P07_F", "Laserdesignator"]
    ]],
    // nothing happens without a weapon in the slot
    ["assertEqual", { private _u = call inv_fnc_newUnit; _u addPrimaryWeaponItem "optic_Aco"; _u addHandgunItem "16Rnd_9x21_Mag"; [primaryWeaponItems _u, handgunMagazine _u, getUnitLoadout _u select 0] }, [["", "", "", ""], [], []]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "arifle_MX_GL_F";
        _u addWeaponItem ["arifle_MX_GL_F", "optic_Arco"];
        _u addWeaponItem ["arifle_MX_GL_F", ["30Rnd_65x39_caseless_mag_Tracer", 12]];
        _u addWeaponItem ["arifle_MX_GL_F", ["1Rnd_HE_Grenade_shell", 1, "GL_3GL_F"], true];
        _u addWeaponItem ["hgun_P07_F", "muzzle_snds_L"];
        [_u weaponAccessories "arifle_MX_GL_F", _u weaponAccessories "hgun_P07_F", weaponsItems _u]
    }, [["", "", "optic_Arco", ""], ["", "", "", ""], [["arifle_MX_GL_F", "", "", "optic_Arco", ["30Rnd_65x39_caseless_mag_Tracer", 12], ["1Rnd_HE_Grenade_shell", 1], ""]]]],
    // weaponsItems: always 7 elements (Arma 1.96+), [] for the second muzzle magazine of single muzzle weapons
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "arifle_MX_F";
        _u addPrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        _u addPrimaryWeaponItem "bipod_01_F_blk";
        _u addWeapon "launch_NLAW_F";
        _u addWeapon "hgun_P07_F";
        _u addHandgunItem "16Rnd_9x21_Mag";
        weaponsItems _u
    }, [["arifle_MX_F", "", "", "", ["30Rnd_65x39_caseless_mag", 30], [], "bipod_01_F_blk"], ["launch_NLAW_F", "", "", "", [], [], ""], ["hgun_P07_F", "", "", "", ["16Rnd_9x21_Mag", 16], [], ""]]],
    // selected weapon
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        private _none = [currentWeapon _u, currentMuzzle _u, currentMagazine _u];
        _u addWeapon "arifle_MX_F";
        _u addPrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        _u addWeapon "hgun_P07_F";
        _u addHandgunItem "16Rnd_9x21_Mag";
        private _default = [currentWeapon _u, currentMuzzle _u, currentMagazine _u];
        _u selectWeapon "hgun_P07_F";
        private _pistol = [currentWeapon _u, currentMuzzle _u, currentMagazine _u];
        _u selectWeapon "launch_NLAW_F";
        private _missing = currentWeapon _u;
        _u selectWeapon ["arifle_MX_F", "arifle_MX_F", "Single"];
        [_none, _default, _pistol, _missing, currentWeapon _u]
    }, [["", "", ""], ["arifle_MX_F", "arifle_MX_F", "30Rnd_65x39_caseless_mag"], ["hgun_P07_F", "hgun_P07_F", "16Rnd_9x21_Mag"], "hgun_P07_F", "arifle_MX_F"]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "hgun_P07_F";
        _u addHandgunItem "16Rnd_9x21_Mag";
        _u addWeapon "arifle_MX_F";
        _u selectWeapon "hgun_P07_F";
        _u removeWeapon "hgun_P07_F";
        currentWeapon _u
    }, "arifle_MX_F"],
    // ammo of the loaded magazine
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "arifle_MX_F";
        _u addPrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        private _full = [_u ammo "arifle_MX_F", needReload _u];
        _u setAmmo ["arifle_MX_F", 12];
        private _part = _u ammo "arifle_MX_F";
        _u setAmmo ["arifle_MX_F", 1000];
        private _clamped = _u ammo "arifle_MX_F";
        _u setAmmo ["arifle_MX_F", 0];
        [_full, _part, _clamped, _u ammo "arifle_MX_F", needReload _u, _u ammo "hgun_P07_F"]
    }, [[30, 0], 12, 30, 0, 1, 0]],
    // reload takes a magazine from the inventory, the empty one is gone
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "arifle_MX_F";
        _u addPrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        _u addMagazine "30Rnd_65x39_caseless_mag";
        _u setAmmo ["arifle_MX_F", 0];
        reload _u;
        [_u ammo "arifle_MX_F", magazines _u, needReload _u]
    }, [30, [], 0]],
    // magazines in the inventory
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addMagazine "30Rnd_65x39_caseless_mag";
        _u addMagazine ["30Rnd_65x39_caseless_mag", 17];
        _u addMagazineGlobal "HandGrenade";
        _u addMagazines ["SmokeShell", 2];
        _u addItemToVest "HandGrenade";
        [magazines _u, magazinesAmmo _u, uniformMagazines _u, vestMagazines _u]
    }, [
        ["30Rnd_65x39_caseless_mag", "30Rnd_65x39_caseless_mag", "HandGrenade", "SmokeShell", "SmokeShell", "HandGrenade"],
        [["30Rnd_65x39_caseless_mag", 30], ["30Rnd_65x39_caseless_mag", 17], ["HandGrenade", 1], ["SmokeShell", 1], ["SmokeShell", 1], ["HandGrenade", 1]],
        ["30Rnd_65x39_caseless_mag", "30Rnd_65x39_caseless_mag", "HandGrenade", "SmokeShell", "SmokeShell"],
        ["HandGrenade"]
    ]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addMagazine ["30Rnd_65x39_caseless_mag", 17];
        _u addMagazine "30Rnd_65x39_caseless_mag";
        _u addMagazines ["SmokeShell", 3];
        _u removeMagazine ["30Rnd_65x39_caseless_mag", 30];
        private _a = magazinesAmmo _u;
        _u removeMagazine "SmokeShell";
        private _b = count magazines _u;
        _u removeMagazines "SmokeShell";
        _u removeMagazineGlobal "30Rnd_65x39_caseless_mag";
        [_a, _b, magazines _u]
    }, [[["30Rnd_65x39_caseless_mag", 17], ["SmokeShell", 1], ["SmokeShell", 1], ["SmokeShell", 1]], 3, []]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addBackpack "B_AssaultPack_mcamo";
        _u addWeapon "arifle_MX_GL_F";
        _u addPrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        _u addPrimaryWeaponItem "1Rnd_HE_Grenade_shell";
        _u addWeapon "hgun_P07_F";
        _u addHandgunItem "16Rnd_9x21_Mag";
        _u addItemToUniform "16Rnd_9x21_Mag";
        _u addItemToVest "HandGrenade";
        _u addItemToBackpack "1Rnd_HE_Grenade_shell";
        magazinesAmmoFull _u
    }, [
        ["30Rnd_65x39_caseless_mag", 30, true, 1, "arifle_MX_GL_F"],
        ["1Rnd_HE_Grenade_shell", 1, true, 1, "arifle_MX_GL_F"],
        ["16Rnd_9x21_Mag", 16, true, 2, "hgun_P07_F"],
        ["16Rnd_9x21_Mag", 16, false, -1, "Uniform"],
        ["HandGrenade", 1, false, -1, "Vest"],
        ["1Rnd_HE_Grenade_shell", 1, false, -1, "Backpack"]
    ]],
    // empty magazines in the containers are left out unless [unit, true] asks for them;
    // an empty loaded magazine still counts for magazinesAmmoFull, the cargo commands list everything
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u forceAddUniform "U_B_CombatUniform_mcam";
        _u addWeapon "arifle_MX_F";
        _u addPrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        _u setAmmo ["arifle_MX_F", 0];
        (uniformContainer _u) addMagazineAmmoCargo ["30Rnd_65x39_caseless_mag", 1, 0];
        (uniformContainer _u) addMagazineAmmoCargo ["30Rnd_65x39_caseless_mag", 1, 12];
        [
            magazines _u, magazinesAmmo _u, magazinesAmmoFull _u,
            magazines [_u, true], magazinesAmmo [_u, true], count magazinesAmmoFull [_u, true], magazinesAmmo [_u, false],
            magazinesAmmoCargo (uniformContainer _u), uniformMagazines _u
        ]
    }, [
        ["30Rnd_65x39_caseless_mag"],
        [["30Rnd_65x39_caseless_mag", 12]],
        [["30Rnd_65x39_caseless_mag", 0, true, 1, "arifle_MX_F"], ["30Rnd_65x39_caseless_mag", 12, false, -1, "Uniform"]],
        ["30Rnd_65x39_caseless_mag", "30Rnd_65x39_caseless_mag"],
        [["30Rnd_65x39_caseless_mag", 0], ["30Rnd_65x39_caseless_mag", 12]],
        3,
        [["30Rnd_65x39_caseless_mag", 12]],
        [["30Rnd_65x39_caseless_mag", 0], ["30Rnd_65x39_caseless_mag", 12]],
        ["30Rnd_65x39_caseless_mag", "30Rnd_65x39_caseless_mag"]
    ]],
    // removeAllWeapons takes weapons and all magazines, items stay
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "arifle_MX_F";
        _u addPrimaryWeaponItem "30Rnd_65x39_caseless_mag";
        _u addWeapon "Binocular";
        _u addItemToVest "30Rnd_65x39_caseless_mag";
        _u addItemToVest "FirstAidKit";
        _u addItemToUniform "arifle_Katiba_F";
        removeAllWeapons _u;
        [weapons _u, magazines _u, items _u, uniformItems _u, binocular _u]
    }, [[], [], ["FirstAidKit"], [], ""]],
    // binoculars and their batteries
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "Laserdesignator";
        _u addBinocularItem "Laserbatteries";
        [binocular _u, binocularMagazine _u, assignedItems _u, (getUnitLoadout _u) select 8]
    }, ["Laserdesignator", ["Laserbatteries"], ["Laserdesignator"], ["Laserdesignator", "", "", "", ["Laserbatteries", 1], [], ""]]]
]
