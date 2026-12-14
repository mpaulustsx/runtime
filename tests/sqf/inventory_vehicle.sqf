// Vehicle weapons and magazines per turret, pylons and ammo cargo.
// Without CfgVehicles a vehicle starts empty; config turrets/pylons are
// covered by inventory_config.sqf.
inv_fnc_vehicle = { "B_MRAP_01_hmg_F" createVehicle [0, 0, 0] };
[
    ["assertEqual", { [magazinesAllTurrets objNull, getPylonMagazines objNull, getAmmoCargo objNull, objNull weaponsTurret [0], objNull magazinesTurret [0]] }, [[], [], 0, [], []]],
    ["assertEqual", { private _v = call inv_fnc_vehicle; [weapons _v, magazines _v, magazinesAllTurrets _v, getPylonMagazines _v, primaryWeapon _v, getUnitLoadout _v] }, [[], [], [], [], "", []]],
    ["assertEqual", {
        private _v = call inv_fnc_vehicle;
        _v addWeaponTurret ["HMG_127", [0]];
        _v addMagazineTurret ["100Rnd_127x99_mag_Tracer_Yellow", [0]];
        _v addMagazineTurret ["100Rnd_127x99_mag_Tracer_Yellow", [0], 40];
        _v addWeaponTurret ["SmokeLauncher", [0, 0]];
        _v addMagazineTurret ["SmokeLauncherMag", [0, 0]];
        _v addWeapon "TruckHorn";
        _v addMagazine "Laserbatteries";
        [_v weaponsTurret [0], _v weaponsTurret [0, 0], _v weaponsTurret [-1], _v magazinesTurret [0], weapons _v, magazines _v]
    }, [["HMG_127"], ["SmokeLauncher"], ["TruckHorn"], ["100Rnd_127x99_mag_Tracer_Yellow", "100Rnd_127x99_mag_Tracer_Yellow"], ["HMG_127", "SmokeLauncher", "TruckHorn"], ["100Rnd_127x99_mag_Tracer_Yellow", "100Rnd_127x99_mag_Tracer_Yellow", "SmokeLauncherMag", "Laserbatteries"]]],
    ["assertEqual", {
        private _v = call inv_fnc_vehicle;
        _v addMagazineTurret ["100Rnd_127x99_mag_Tracer_Yellow", [0]];
        _v addMagazineTurret ["100Rnd_127x99_mag_Tracer_Yellow", [0], 40];
        _v addMagazineTurret ["SmokeLauncherMag", [0, 0]];
        (magazinesAllTurrets _v) apply { [_x select 0, _x select 1, _x select 2] }
    }, [["100Rnd_127x99_mag_Tracer_Yellow", [0], 100], ["100Rnd_127x99_mag_Tracer_Yellow", [0], 40], ["SmokeLauncherMag", [0, 0], 1]]],
    // magazine ids are unique
    ["assertEqual", {
        private _v = call inv_fnc_vehicle;
        _v addMagazineTurret ["100Rnd_127x99_mag", [0]];
        _v addMagazineTurret ["100Rnd_127x99_mag", [0]];
        private _ids = (magazinesAllTurrets _v) apply { _x select 3 };
        [count _ids, (_ids select 0) != (_ids select 1), count ((magazinesAllTurrets _v) select 0)]
    }, [2, true, 5]],
    ["assertEqual", {
        private _v = call inv_fnc_vehicle;
        _v addMagazineTurret ["100Rnd_127x99_mag", [0]];
        _v addMagazineTurret ["100Rnd_127x99_mag", [0]];
        _v setMagazineTurretAmmo ["100Rnd_127x99_mag", 7, [0]];
        private _a = [_v magazineTurretAmmo ["100Rnd_127x99_mag", [0]], _v magazineTurretAmmo ["200Rnd_127x99_mag", [0]]];
        _v setMagazineTurretAmmo ["100Rnd_127x99_mag", 0, [0]];
        _a + [_v magazinesTurret [0], _v magazinesTurret [[0], true]]
    }, [7, 0, ["100Rnd_127x99_mag"], ["100Rnd_127x99_mag", "100Rnd_127x99_mag"]]],
    ["assertEqual", {
        private _v = call inv_fnc_vehicle;
        _v addWeaponTurret ["HMG_127", [0]];
        _v addWeaponTurret ["GMG_40mm", [0]];
        { _v addMagazineTurret [_x, [0]] } forEach ["100Rnd_127x99_mag", "100Rnd_127x99_mag", "96Rnd_40mm_G_belt"];
        _v removeMagazineTurret ["100Rnd_127x99_mag", [0]];
        private _a = _v magazinesTurret [0];
        _v removeMagazinesTurret ["100Rnd_127x99_mag", [0]];
        _v removeWeaponTurret ["HMG_127", [0]];
        [_a, _v magazinesTurret [0], _v weaponsTurret [0]]
    }, [["100Rnd_127x99_mag", "96Rnd_40mm_G_belt"], ["96Rnd_40mm_G_belt"], ["GMG_40mm"]]],
    ["assertEqual", {
        private _v = call inv_fnc_vehicle;
        _v addWeapon "HMG_127";
        _v addMagazine "100Rnd_127x99_mag";
        _v removeMagazine "100Rnd_127x99_mag";
        _v removeWeapon "HMG_127";
        [weapons _v, magazines _v]
    }, [[], []]],
    // setVehicleAmmo scales every magazine to its capacity
    ["assertEqual", {
        private _v = call inv_fnc_vehicle;
        _v addMagazineTurret ["100Rnd_127x99_mag", [0], 3];
        _v addMagazineTurret ["96Rnd_40mm_G_belt", [0]];
        _v setVehicleAmmo 0.5;
        private _a = (magazinesAllTurrets _v) apply { _x select 2 };
        _v setVehicleAmmoDef 1;
        [_a, (magazinesAllTurrets _v) apply { _x select 2 }]
    }, [[50, 48], [100, 96]]],
    ["assertEqual", {
        private _v = call inv_fnc_vehicle;
        private _a = getAmmoCargo _v;
        _v setAmmoCargo 0.25;
        [_a, getAmmoCargo _v]
    }, [0, 0.25]],
    // pylons
    ["assertEqual", {
        private _v = "B_Plane_CAS_01_dynamicLoadout_F" createVehicle [0, 0, 0];
        private _ok = _v setPylonLoadout [1, "PylonRack_1Rnd_Missile_AA_04_F"];
        _v setPylonLoadout [3, "PylonMissile_1Rnd_BombCluster_01_F", true, []];
        private _a = [_ok, getPylonMagazines _v, _v ammoOnPylon 1, _v ammoOnPylon 2, _v ammoOnPylon 3];
        _v setAmmoOnPylon [1, 0];
        _v setPylonLoadout [3, ""];
        _a + [_v ammoOnPylon 1, getPylonMagazines _v, magazinesAllTurrets _v, _v getCompatiblePylonMagazines 1]
    }, [true, ["PylonRack_1Rnd_Missile_AA_04_F", "", "PylonMissile_1Rnd_BombCluster_01_F"], 1, 0, 1, 0, ["PylonRack_1Rnd_Missile_AA_04_F", "", ""], [], []]],
    ["assertEqual", { private _v = call inv_fnc_vehicle; [_v setPylonLoadout ["", "PylonRack_1Rnd_Missile_AA_04_F"], getPylonMagazines _v, _v ammoOnPylon "pylon1"] }, [false, [], 0]]
]
