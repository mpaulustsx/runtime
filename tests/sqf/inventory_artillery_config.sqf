// Artillery with config: artilleryLock in CfgAmmo decides what is artillery
// ammunition, magazine/weapon initSpeed and the fire modes' artilleryCharge
// give the muzzle velocities, and the turret's maxElev (80 degrees without
// config) the low end of every mode's range (high angle, no air friction:
// v^2 sin(2 maxElev) / g .. v^2 / g). The class names avoid Arma's naming
// conventions on purpose, so nothing here is artillery by name.
configparse__ '
class CfgAmmo
{
    class test_ammo_base { artilleryLock = 0; };
    class test_arty_he: test_ammo_base { artilleryLock = 1; };
    class test_arty_smoke: test_arty_he {};
    class test_direct_ap: test_ammo_base {};
};
class CfgMagazines
{
    class test_arty_mag_base { count = 1; initSpeed = 100; };
    class test_shells: test_arty_mag_base { count = 6; ammo = "test_arty_he"; };
    class test_smokes: test_arty_mag_base { count = 4; ammo = "test_arty_smoke"; initSpeed = 50; };
    class test_ap: test_arty_mag_base { count = 10; ammo = "test_direct_ap"; };
    class test_mg_belt: test_arty_mag_base { count = 100; ammo = "test_direct_ap"; };
};
class CfgWeapons
{
    class test_mode_base { artilleryCharge = 1; };
    class test_tube
    {
        magazines[] = { "test_shells", "test_smokes", "test_ap", "test_unlisted_shells" };
        modes[] = { "Low", "High" };
        class Low: test_mode_base { artilleryCharge = 0.5; };
        class High: test_mode_base {};
    };
    class test_fast_tube: test_tube { initSpeed = -2; };
    class test_mg { magazines[] = { "test_mg_belt" }; };
};
class CfgVehicles
{
    class test_arty_gunner { simulation = "soldier"; };
    class test_frame { class Turrets { class MainTurret {}; }; };
    class test_battery: test_frame
    {
        class Turrets
        {
            class MainTurret
            {
                maxElev = 75;
                weapons[] = { "test_tube" };
                magazines[] = { "test_shells", "test_shells", "test_smokes", "test_ap" };
                class Turrets
                {
                    class CommanderTurret { weapons[] = { "test_mg" }; magazines[] = { "test_mg_belt" }; };
                };
            };
        };
    };
};
';
// createVehicle only attaches the class config to the object with classname
// checks on (sqfvm -c, the cli.artillery_config test). Without them the
// battery gets the same loadout by hand and keeps the default maxElev.
arty_fnc_crew = {
    private _u = (createGroup west) createUnit ["test_arty_gunner", [0, 0, 0], [], 0, "NONE"];
    _u moveInGunner _this;
    _this
};
arty_fnc_battery = {
    private _v = "test_battery" createVehicle [0, 0, 0];
    if (magazinesAllTurrets _v isEqualTo []) then {
        _v addWeaponTurret ["test_tube", [0]];
        _v addWeaponTurret ["test_mg", [0, 0]];
        { _v addMagazineTurret [_x, [0]] } forEach ["test_shells", "test_shells", "test_smokes", "test_ap"];
        _v addMagazineTurret ["test_mg_belt", [0, 0]];
    };
    _v call arty_fnc_crew
};
arty_fnc_bare = {
    params ["_weapon", "_mags"];
    private _v = ("test_frame" createVehicle [0, 0, 0]) call arty_fnc_crew;
    _v addWeaponTurret [_weapon, [0]];
    { _v addMagazineTurret [_x, [0]] } forEach _mags;
    _v
};
arty_fnc_inRange = {
    params ["_v", "_mag", "_distances"];
    _distances apply { [_x, 0, 0] inRangeOfArtillery [[_v], _mag] }
};
[
    ["setup", {
        private _v = call arty_fnc_battery;
        private _tube = ["test_tube", ["test_shells", "test_smokes", "test_unlisted_shells"]] call arty_fnc_bare;
        [] call _this;
    }],

    // ---- what is artillery ammunition
    ["assertEqual", ["artilleryLock ammo of the turret's weapon, not the AP rounds or the commander's MG", {
        [getArtilleryAmmo [_v], magazinesAllTurrets _v apply { _x select 0 }]
    }], [["test_shells", "test_smokes"], ["test_shells", "test_shells", "test_smokes", "test_ap", "test_mg_belt"]]],
    ["assertEqual", ["a magazine the config does not know is artillery when its weapon fires artilleryLock ammo", {
        _v addMagazineTurret ["test_unlisted_shells", [0]];
        private _bare = ["mg_of_unknown_kind", ["test_unlisted_shells"]] call arty_fnc_bare;
        [getArtilleryAmmo [_v], getArtilleryAmmo [_bare]]
    }], [["test_shells", "test_smokes", "test_unlisted_shells"], []]],
    ["assertEqual", ["config ammo decides for a weapon the config does not know, whatever its name", {
        [getArtilleryAmmo [["some_gun", ["test_shells"]] call arty_fnc_bare], getArtilleryAmmo [["mortar_x", ["test_ap"]] call arty_fnc_bare]]
    }], [["test_shells"], []]],
    ["assertEqual", ["a config weapon only fires the magazines it lists", {
        getArtilleryAmmo [["test_mg", ["test_shells"]] call arty_fnc_bare]
    }], []],

    // ---- ranges at the default 80 degrees: test_shells at 100 m/s, modes at 0.5 and 1
    // Low: 87.2 .. 254.9 m, High: 348.8 .. 1019.7 m
    ["assertEqual", ["each fire mode covers its own band", {
        [_tube, "test_shells", [85, 90, 250, 260, 345, 350, 1015, 1025]] call arty_fnc_inRange
    }], [false, true, true, false, false, true, true, false]],
    ["assertEqual", ["the magazine's own initSpeed: test_smokes at 50 m/s", {
        // Low: 21.8 .. 63.7 m, High: 87.2 .. 254.9 m
        [_tube, "test_smokes", [20, 25, 60, 70, 85, 90, 250, 260]] call arty_fnc_inRange
    }], [false, true, true, false, false, true, true, false]],
    ["assertEqual", ["artillery magazines without an initSpeed use the 50 m .. 40 km band", {
        [_tube, "test_unlisted_shells", [40, 60, 39000, 41000]] call arty_fnc_inRange
    }], [false, true, true, false]],
    ["assertEqual", ["non-artillery ammo is never in range", { [_v, "test_ap", [90, 350, 600]] call arty_fnc_inRange }], [false, false, false]],
    ["assertEqual", ["a negative weapon initSpeed scales the magazine's", {
        // 200 m/s at full charge: up to 4078.9 m
        private _fast = ["test_fast_tube", ["test_shells"]] call arty_fnc_bare;
        [[_fast, "test_shells", [3000, 4070, 4090]] call arty_fnc_inRange, [_tube, "test_shells", [3000]] call arty_fnc_inRange]
    }], [[true, true, false], [false]]],
    ["assertEqual", ["the turret's maxElev from the vehicle config", {
        // 75 degrees - Low: 127.5 .. 254.9 m, High: 509.9 .. 1019.7 m
        private _expected = [false, true, true, false, false, true, true, false];
        if (magazinesAllTurrets ("test_battery" createVehicle [0, 0, 0]) isEqualTo []) then {
            _expected = [true, true, true, false, true, true, true, false];  // 80 degrees
        };
        ([_v, "test_shells", [120, 130, 250, 260, 500, 520, 1015, 1025]] call arty_fnc_inRange) isEqualTo _expected
    }], true],

    // ---- ETA: the slowest mode reaching the target, high angle
    ["assertTrue", ["getArtilleryETA uses the slowest reaching mode", {
        private _expected = {
            params ["_v0", "_d"];
            private _angle = (180 - asin (9.8066 * _d / (_v0 * _v0))) / 2;
            2 * _v0 * sin _angle / 9.8066
        };
        private _near = _tube getArtilleryETA [[200, 0, 0], "test_shells"];
        private _far = _tube getArtilleryETA [[600, 0, 0], "test_shells"];
        (abs (_near - ([50, 200] call _expected)) < 0.01)
        && { abs (_far - ([100, 600] call _expected)) < 0.01 }
        && { (_tube getArtilleryETA [[300, 0, 0], "test_shells"]) == -1 }
        && { (_v getArtilleryETA [[300, 0, 0], "test_shells"]) == -1 }
    }]],

    // ---- firing
    ["assertEqual", ["doArtilleryFire takes the rounds from the first magazine able to reach", {
        _v doArtilleryFire [[600, 0, 0], "test_shells", 4];
        _v doArtilleryFire [[300, 0, 0], "test_shells", 4];
        _v doArtilleryFire [[600, 0, 0], "test_ap", 4];
        _v doArtilleryFire [[200, 0, 0], "test_smokes", 1];
        [magazinesAllTurrets _v apply { _x select 2 }, currentWeapon _v]
    }], [[2, 6, 3, 10, 100], "test_tube"]]
]
