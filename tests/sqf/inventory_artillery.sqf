// Artillery without config: getArtilleryAmmo, inRangeOfArtillery,
// doArtilleryFire and getArtilleryETA on the vehicle magazine state. With no
// config to ask, a turret magazine is artillery when its turret has a weapon
// whose class name (or the magazine's) is an artillery one, and the range is
// the default 50 m .. 40 km band; inventory_artillery_config.sqf covers the
// config rules and the ballistic ranges.
[
    ["setup", {
        private _v = "B_Mortar_01_F" createVehicle [0, 0, 0];
        _v addWeaponTurret ["mortar_82mm", [0]];
        _v addMagazineTurret ["8Rnd_82mm_Mo_shells", [0]];
        _v addMagazineTurret ["8Rnd_82mm_Mo_shells", [0]];
        _v addMagazineTurret ["8Rnd_82mm_Mo_Flare_white", [0]];
        _v addWeaponTurret ["HMG_127", [0, 0]];
        _v addMagazineTurret ["100Rnd_127x99_mag", [0, 0]];
        private _u = (createGroup west) createUnit ["B_Soldier_F", [0, 0, 0], [], 0, "NONE"];
        _u moveInGunner _v;
        [] call _this;
    }],

    // ---- getArtilleryAmmo
    ["assertEqual", ["artillery magazines, each once, not the HMG's", { getArtilleryAmmo [_v] }], ["8Rnd_82mm_Mo_shells", "8Rnd_82mm_Mo_Flare_white"]],
    ["assertEqual", ["null, empty and non-artillery input", {
        private _truck = "B_Truck_01_transport_F" createVehicle [0, 0, 0];
        _truck addWeaponTurret ["HMG_127", [0]];
        _truck addMagazineTurret ["100Rnd_127x99_mag", [0]];
        [getArtilleryAmmo [], getArtilleryAmmo [objNull], getArtilleryAmmo [_truck], getArtilleryAmmo [objNull, _v, 1]]
    }], [[], [], [], ["8Rnd_82mm_Mo_shells", "8Rnd_82mm_Mo_Flare_white"]]],
    ["assertEqual", ["a magazine needs an artillery weapon on its own turret", {
        private _w = "Land_Wreck_F" createVehicle [0, 0, 0];
        _w addMagazineTurret ["8Rnd_82mm_Mo_shells", [0]];
        private _a = getArtilleryAmmo [_w];
        _w addWeaponTurret ["mortar_82mm", [1]];
        private _b = getArtilleryAmmo [_w];
        _w addWeaponTurret ["mortar_82mm", [0]];
        [_a, _b, getArtilleryAmmo [_w]]
    }], [[], [], ["8Rnd_82mm_Mo_shells"]]],
    ["assertEqual", ["an artillery magazine name makes an unknown weapon fire it", {
        private _w = "Land_Wreck_F" createVehicle [0, 0, 0];
        _w addWeaponTurret ["my_tube", [0]];
        _w addMagazineTurret ["32Rnd_155mm_Mo_shells", [0]];
        _w addMagazineTurret ["my_shells", [0]];
        getArtilleryAmmo [_w]
    }], ["32Rnd_155mm_Mo_shells"]],
    ["assertEqual", ["empty magazines are not available", {
        _v setMagazineTurretAmmo ["8Rnd_82mm_Mo_Flare_white", 0, [0]];
        getArtilleryAmmo [_v]
    }], ["8Rnd_82mm_Mo_shells"]],
    ["assertEqual", ["a crew member stands for the vehicle", { getArtilleryAmmo [_u] }], ["8Rnd_82mm_Mo_shells", "8Rnd_82mm_Mo_Flare_white"]],

    // ---- inRangeOfArtillery: pos inRangeOfArtillery [units, magazine]
    ["assertEqual", ["the default band is 50 m to 40 km", {
        [
            [1000, 0, 0] inRangeOfArtillery [[_v], "8Rnd_82mm_Mo_shells"],
            [0, 50] inRangeOfArtillery [[_v], "8Rnd_82mm_Mo_shells"],
            [0, 49] inRangeOfArtillery [[_v], "8Rnd_82mm_Mo_shells"],
            [40000, 0, 0] inRangeOfArtillery [[_v], "8Rnd_82mm_Mo_shells"],
            [40001, 0, 0] inRangeOfArtillery [[_v], "8Rnd_82mm_Mo_shells"]
        ]
    }], [true, true, false, true, false]],
    ["assertEqual", ["the range is measured in 2D from the gun", {
        _v setPos [5000, 5000, 0];
        [[5000, 5030, 0] inRangeOfArtillery [[_v], "8Rnd_82mm_Mo_shells"], [5000, 5100, 500] inRangeOfArtillery [[_v], "8Rnd_82mm_Mo_shells"]]
    }], [false, true]],
    ["assertEqual", ["the magazine class is case-sensitive and must be artillery ammo", {
        [
            [1000, 0] inRangeOfArtillery [[_v], "8rnd_82mm_mo_shells"],
            [1000, 0] inRangeOfArtillery [[_v], "100Rnd_127x99_mag"],
            [1000, 0] inRangeOfArtillery [[_v], ""]
        ]
    }], [false, false, false]],
    ["assertEqual", ["every unit must be able to fire, none given is true", {
        private _empty = "B_Mortar_01_F" createVehicle [0, 0, 0];
        _empty addWeaponTurret ["mortar_82mm", [0]];
        _empty addMagazineTurret ["8Rnd_82mm_Mo_shells", [0]];
        [
            [1000, 0] inRangeOfArtillery [[_v, _u], "8Rnd_82mm_Mo_shells"],
            [1000, 0] inRangeOfArtillery [[_v, _empty], "8Rnd_82mm_Mo_shells"],
            [1000, 0] inRangeOfArtillery [[_v, objNull], "8Rnd_82mm_Mo_shells"],
            [1000, 0] inRangeOfArtillery [[], "8Rnd_82mm_Mo_shells"]
        ]
    }], [true, false, false, true]],
    ["assertEqual", ["an empty, a dead or an out of ammo gun cannot fire", {
        private _a = [1000, 0] inRangeOfArtillery [[_v], "8Rnd_82mm_Mo_Flare_white"];
        _v setMagazineTurretAmmo ["8Rnd_82mm_Mo_Flare_white", 0, [0]];
        private _b = [1000, 0] inRangeOfArtillery [[_v], "8Rnd_82mm_Mo_Flare_white"];
        moveOut _u;
        private _c = [1000, 0] inRangeOfArtillery [[_v], "8Rnd_82mm_Mo_shells"];
        _u moveInGunner _v;
        _v setDamage 1;
        [_a, _b, _c, [1000, 0] inRangeOfArtillery [[_v], "8Rnd_82mm_Mo_shells"]]
    }], [true, false, false, false]],

    // ---- doArtilleryFire
    ["assertEqual", ["the burst comes out of the first magazine and selects the weapon", {
        _v selectWeapon "HMG_127";
        _v doArtilleryFire [[1000, 0, 0], "8Rnd_82mm_Mo_shells", 3];
        [(magazinesAllTurrets _v) apply { _x select 2 }, currentWeapon _v]
    }], [[5, 8, 8, 100], "mortar_82mm"]],
    ["assertEqual", ["a burst never goes past the magazine, the next order takes the next one", {
        _v doArtilleryFire [[1000, 0, 0], "8Rnd_82mm_Mo_shells", 7];
        private _a = (magazinesAllTurrets _v) apply { _x select 2 };
        _v doArtilleryFire [[1000, 0, 0], "8Rnd_82mm_Mo_shells", 2];
        private _b = (magazinesAllTurrets _v) apply { _x select 2 };
        _v doArtilleryFire [[1000, 0, 0], "8Rnd_82mm_Mo_shells", 20];
        [_a, _b, (magazinesAllTurrets _v) apply { _x select 2 }, getArtilleryAmmo [_v]]
    }], [[1, 8, 8, 100], [0, 8, 8, 100], [0, 0, 8, 100], ["8Rnd_82mm_Mo_Flare_white"]]],
    ["assertEqual", ["rounds below 1 still fire one, an array fires its first unit", {
        _v doArtilleryFire [[1000, 0, 0], "8Rnd_82mm_Mo_Flare_white", 0];
        [_v, objNull] doArtilleryFire [[1000, 0, 0], "8Rnd_82mm_Mo_Flare_white", -3];
        [objNull, _v] doArtilleryFire [[1000, 0, 0], "8Rnd_82mm_Mo_Flare_white", 1];
        [] doArtilleryFire [[1000, 0, 0], "8Rnd_82mm_Mo_Flare_white", 1];
        _u doArtilleryFire [[1000, 0, 0], "8Rnd_82mm_Mo_Flare_white", 1.9];
        _v magazineTurretAmmo ["8Rnd_82mm_Mo_Flare_white", [0]]
    }], 5],
    ["assertEqual", ["nothing is fired out of range, without crew, for other magazines or objNull", {
        _v doArtilleryFire [[50000, 0, 0], "8Rnd_82mm_Mo_shells", 1];
        _v doArtilleryFire [[1000, 0, 0], "100Rnd_127x99_mag", 1];
        _v doArtilleryFire [[1000, 0, 0], "8rnd_82mm_mo_shells", 1];
        objNull doArtilleryFire [[1000, 0, 0], "8Rnd_82mm_Mo_shells", 1];
        moveOut _u;
        _v doArtilleryFire [[1000, 0, 0], "8Rnd_82mm_Mo_shells", 1];
        (magazinesAllTurrets _v) apply { _x select 2 }
    }], [8, 8, 8, 100]],

    // ---- getArtilleryETA
    ["assertEqual", ["-1 when the shot is impossible", {
        [
            _v getArtilleryETA [[10, 0, 0], "8Rnd_82mm_Mo_shells"],
            _v getArtilleryETA [[1000, 0, 0], "100Rnd_127x99_mag"],
            objNull getArtilleryETA [[1000, 0, 0], "8Rnd_82mm_Mo_shells"]
        ]
    }], [-1, -1, -1]],
    ["assertTrue", ["the default band flies high angle at the 40 km velocity", {
        private _v0 = sqrt (9.8066 * 40000);
        private _eta = _v getArtilleryETA [[0, 20000, 0], "8Rnd_82mm_Mo_shells"];
        private _angle = (180 - asin (9.8066 * 20000 / (_v0 * _v0))) / 2;
        private _near = _v getArtilleryETA [[0, 1000, 0], "8Rnd_82mm_Mo_shells"];
        (abs (_eta - 2 * _v0 * sin _angle / 9.8066) < 0.01) && { _near > _eta }
    }]]
]
