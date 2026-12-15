// Crew seats, assignments, locks, fuel/engine, hitpoints and animation sources (ops_units.cpp).
// Without the classname check the test vehicles have no config, so they get the
// default layout: driver, gunner [0], commander [0,0] and cargo seats 0..7.
[
    ["setup", {
        private _g = createGroup west;
        private _u = _g createUnit ["B_Soldier_F", [0,0,0], [], 0, "NONE"];
        private _u2 = _g createUnit ["B_Soldier_F", [1,0,0], [], 0, "NONE"];
        private _u3 = _g createUnit ["B_Soldier_F", [2,0,0], [], 0, "NONE"];
        private _v = "B_MRAP_01_F" createVehicle [10,10,0];
        [] call _this;
    }],

    // ---- moveIn* / crew / vehicle
    ["assertEqual", ["a new vehicle has no crew", { [crew _v, fullCrew _v] }], [[], []]],
    ["assertTrue",  ["moveInDriver", { _u moveInDriver _v; (driver _v isEqualTo _u) && { vehicle _u isEqualTo _v } && { objectParent _u isEqualTo _v } }]],
    ["assertTrue",  ["moveInGunner", { _u moveInGunner _v; gunner _v isEqualTo _u }]],
    ["assertTrue",  ["moveInCommander", { _u moveInCommander _v; commander _v isEqualTo _u }]],
    ["assertTrue",  ["moveInCargo fills cargo seats in order", { _u moveInCargo _v; _u2 moveInCargo _v; (crew _v isEqualTo [_u, _u2]) && { _u in _v } }]],
    ["assertTrue",  ["moveInCargo array picks the seat", { _u moveInCargo [_v, 3]; fullCrew _v isEqualTo [[_u, "cargo", 3, [], false]] }]],
    ["assertTrue",  ["moveInTurret", { _u moveInTurret [_v, [0]]; (gunner _v isEqualTo _u) && { fullCrew _v isEqualTo [[_u, "gunner", -1, [0], false]] } }]],
    ["assertEqual", ["a taken seat is refused", { _u moveInDriver _v; _u2 moveInDriver _v; [driver _v isEqualTo _u, vehicle _u2 isEqualTo _u2] }], [true, true]],
    ["assertTrue",  ["moveInAny takes the first free seat: driver, commander, gunner, cargo", {
        (_u moveInAny _v) && { _u2 moveInAny _v } && { _u3 moveInAny _v }
        && { driver _v isEqualTo _u } && { commander _v isEqualTo _u2 } && { gunner _v isEqualTo _u3 }
    }]],
    ["assertTrue",  ["switching seats frees the old one", { _u moveInDriver _v; _u moveInGunner _v; isNull driver _v && { gunner _v isEqualTo _u } && { count crew _v == 1 } }]],
    ["assertTrue",  ["seated units move with the vehicle's position", { _u moveInDriver _v; getPos _u isEqualTo getPos _v }]],
    ["assertEqual", ["seated units follow the vehicle when it is moved later", {
        _u moveInDriver _v; _u2 moveInCargo _v;
        _v setPos [500, 500, 0];
        [getPos _u, getPos _u2, _u distance _v, _u2 distance2D _v, getPos leader _g]
    }], [[500, 500, 0], [500, 500, 0], 0, 0, [500, 500, 0]]],
    ["assertEqual", ["seated units follow setPosASL and setPosWorld of the vehicle", {
        _u moveInGunner _v;
        _v setPosASL [200, 100, 0];
        private _a = getPosASL _u;
        _v setPosWorld [300, 100, 0];
        [_a, (getPosWorld _u) select [0, 2]]
    }], [[200, 100, 0], [300, 100]]],
    ["assertEqual", ["a unit getting out stands where the vehicle is now", { _u moveInDriver _v; _v setPos [500, 500, 0]; moveOut _u; getPos _u }], [500, 500, 0]],
    ["assertTrue",  ["moveOut", { _u moveInDriver _v; moveOut _u; (vehicle _u isEqualTo _u) && { isNull driver _v } && { crew _v isEqualTo [] } }]],
    ["assertTrue",  ["vehicle of a unit on foot is the unit", { vehicle _u isEqualTo _u }]],
    ["assertTrue",  ["effectiveCommander prefers commander, then gunner, then driver", {
        _u moveInDriver _v; private _a = effectiveCommander _v;
        _u2 moveInGunner _v; private _b = effectiveCommander _v;
        _u3 moveInCommander _v;
        (_a isEqualTo _u) && { _b isEqualTo _u2 } && { effectiveCommander _v isEqualTo _u3 }
    }]],
    ["assertTrue",  ["effectiveCommander of an empty vehicle", { isNull effectiveCommander _v }]],
    ["assertTrue",  ["effectiveCommander of a unit is the unit", { effectiveCommander _u isEqualTo _u }]],

    // ---- deleting crew and crewed vehicles
    ["assertEqual", ["a deleted cargo unit leaves crew and fullCrew", {
        _u moveInCargo _v; _u2 moveInCargo _v;
        deleteVehicle _u;
        [crew _v isEqualTo [_u2], count fullCrew _v]
    }], [true, 1]],
    ["assertEqual", ["crew of a vehicle whose crew was all deleted is empty", {
        _u moveInCargo _v; _u2 moveInCargo _v; _u3 moveInTurret [_v, [0]];
        deleteVehicle _u; deleteVehicle _u2; deleteVehicle _u3;
        [crew _v, fullCrew _v, isNull gunner _v]
    }], [[], [], true]],
    ["assertTrue",  ["a deleted driver frees the seat for the next unit", {
        _u moveInDriver _v; deleteVehicle _u;
        _u2 moveInDriver _v;
        (driver _v isEqualTo _u2) && { crew _v isEqualTo [_u2] }
    }]],
    ["assertTrue",  ["a deleted vehicle leaves its crew standing where it was", {
        _u moveInDriver _v; _u2 moveInCargo _v;
        _v setPos [300, 300, 0];
        deleteVehicle _v;
        (vehicle _u isEqualTo _u) && { isNull objectParent _u2 } && { (getPos _u2) isEqualTo [300, 300, 0] } && { alive _u }
    }]],

    // ---- fullCrew
    ["assertEqual", ["fullCrew with empty seats", { count fullCrew [_v, "", true] }], 11],
    ["assertEqual", ["fullCrew empty seats are objNull", { (fullCrew [_v, "driver", true]) apply { [isNull (_x#0), _x#1] } }], [[true, "driver"]]],
    ["assertEqual", ["fullCrew cargo seats", { (fullCrew [_v, "cargo", true]) apply { _x#2 } }], [0,1,2,3,4,5,6,7]],
    ["assertEqual", ["fullCrew turret filter is case-insensitive", { (fullCrew [_v, "Turret", true]) apply { _x#3 } }], []],
    ["assertEqual", ["fullCrew gunner/commander turret paths", { [(fullCrew [_v, "gunner", true]) apply { _x#3 }, (fullCrew [_v, "commander", true]) apply { _x#3 }] }], [[[0]], [[0,0]]]],
    ["assertEqual", ["fullCrew of a unit", { fullCrew _u }], []],
    ["assertEqual", ["emptyPositions", { _u moveInCargo _v; [_v emptyPositions "cargo", _v emptyPositions "Driver", _v emptyPositions "gunner"] }], [7, 1, 1]],

    // ---- assignments
    ["assertEqual", ["assignedVehicleRole of an unassigned unit", { assignedVehicleRole _u }], []],
    ["assertEqual", ["assignAsDriver", { _u assignAsDriver _v; [assignedVehicle _u isEqualTo _v, assignedVehicleRole _u, assignedDriver _v isEqualTo _u, vehicle _u isEqualTo _u] }], [true, ["Driver"], true, true]],
    ["assertEqual", ["assignAsGunner", { _u assignAsGunner _v; [assignedVehicleRole _u, assignedGunner _v isEqualTo _u] }], [["Turret", [0]], true]],
    ["assertEqual", ["assignAsCommander", { _u assignAsCommander _v; [assignedVehicleRole _u, assignedCommander _v isEqualTo _u] }], [["Turret", [0,0]], true]],
    ["assertEqual", ["assignAsCargo", { _u assignAsCargo _v; [assignedVehicleRole _u, assignedCargo _v isEqualTo [_u]] }], [["Cargo"], true]],
    ["assertEqual", ["assignAsCargoIndex", { _u assignAsCargoIndex [_v, 2]; assignedVehicleRole _u }], ["Cargo", 2]],
    ["assertEqual", ["assignAsTurret", { _u assignAsTurret [_v, [0]]; assignedVehicleRole _u }], ["Turret", [0]]],
    ["assertEqual", ["moveIn* also assigns", { _u moveInCargo [_v, 4]; assignedVehicleRole _u }], ["Cargo", 4]],
    ["assertTrue",  ["unassignVehicle drops the assignment but not the seat", {
        _u moveInDriver _v; unassignVehicle _u;
        (isNull assignedVehicle _u) && { driver _v isEqualTo _u }
    }]],
    ["assertTrue",  ["orderGetIn true seats the assigned units", { _u assignAsDriver _v; [_u] orderGetIn true; driver _v isEqualTo _u }]],
    ["assertTrue",  ["orderGetIn false gets them out", { _u moveInDriver _v; [_u] orderGetIn false; crew _v isEqualTo [] }]],
    ["assertTrue",  ["doGetOut gets the unit out at once", { _u moveInDriver _v; doGetOut _u; vehicle _u isEqualTo _u }]],
    ["assertTrue",  ["doGetOut array", { _u moveInDriver _v; _u2 moveInCargo _v; doGetOut [_u, _u2]; crew _v isEqualTo [] }]],
    ["assertTrue",  ["leaveVehicle unassigns and gets out", { _u moveInDriver _v; _u leaveVehicle _v; (crew _v isEqualTo []) && { isNull assignedVehicle _u } }]],
    ["assertTrue",  ["group leaveVehicle", { _g addVehicle _v; _u moveInDriver _v; _g leaveVehicle _v; (crew _v isEqualTo []) && { assignedVehicles _g isEqualTo [] } }]],
    ["assertTrue",  ["addVehicle is read back by assignedVehicles", { _g addVehicle _v; assignedVehicles _g isEqualTo [_v] }]],
    ["assertNil",   ["allowGetIn is accepted", { [_u] allowGetIn false }]],

    // ---- locks
    ["assertEqual", ["locked defaults to 1", { locked _v }], 1],
    ["assertEqual", ["lock number", { _v lock 2; locked _v }], 2],
    ["assertEqual", ["lock boolean", { _v lock true; private _a = locked _v; _v lock false; [_a, locked _v] }], [2, 0]],
    ["assertEqual", ["setVehicleLock", { _v setVehicleLock "LOCKEDPLAYER"; locked _v }], 3],
    ["assertEqual", ["locked objNull", { locked objNull }], -1],
    ["assertEqual", ["lockCargo all", { _v lockCargo true; [_v lockedCargo 0, _v lockedCargo 7] }], [true, true]],
    ["assertEqual", ["lockCargo one seat", { _v lockCargo [1, true]; [_v lockedCargo 0, _v lockedCargo 1] }], [false, true]],
    ["assertTrue",  ["lockDriver", { _v lockDriver true; lockedDriver _v }]],
    ["assertTrue",  ["lockTurret", { _v lockTurret [[0], true]; _v lockedTurret [0] }]],
    ["assertFalse", ["unlocked turret", { _v lockedTurret [0,0] }]],
    ["assertFalse", ["moveInAny skips locked seats", {
        _v lockDriver true; _v lockTurret [[0], true]; _v lockTurret [[0,0], true]; _v lockCargo true;
        _u moveInAny _v
    }]],
    ["assertFalse", ["moveInAny refuses a locked vehicle", { _v lock 2; _u moveInAny _v }]],
    ["assertTrue",  ["moveInCargo ignores locks, as in Arma", { _v lockCargo true; _v lock 2; _u moveInCargo _v; vehicle _u isEqualTo _v }]],

    // ---- fuel / engine / cargo resources
    ["assertEqual", ["fuel defaults to full", { fuel _v }], 1],
    ["assertEqual", ["setFuel", { _v setFuel 0.25; fuel _v }], 0.25],
    ["assertEqual", ["fuel of a unit", { fuel _u }], 0],
    ["assertFalse", ["the engine starts off", { isEngineOn _v }]],
    ["assertTrue",  ["engineOn", { _v engineOn true; isEngineOn _v }]],
    ["assertFalse", ["no engine without fuel", { _v setFuel 0; _v engineOn true; isEngineOn _v }]],
    ["assertFalse", ["running out of fuel stops the engine", { _v engineOn true; _v setFuel 0; isEngineOn _v }]],
    ["assertFalse", ["a wreck's engine does not start", { _v setDamage 1; _v engineOn true; isEngineOn _v }]],
    ["assertEqual", ["fuel/ammo/repair cargo default to 0", { [getFuelCargo _v, getAmmoCargo _v, getRepairCargo _v] }], [0, 0, 0]],
    ["assertEqual", ["fuel/ammo/repair cargo are read back", {
        _v setFuelCargo 0.5; _v setAmmoCargo 1; _v setRepairCargo 2;
        [getFuelCargo _v, getAmmoCargo _v, getRepairCargo _v]
    }], [0.5, 1, 1]],
    ["assertEqual", ["cargo resources of objNull", { getFuelCargo objNull }], -1],

    // ---- hitpoints / damage
    ["assertEqual", ["vehicle hitpoints", { getAllHitPointsDamage _v }], [["HitHull", "HitEngine", "HitFuel", "HitBody"], ["hull", "engine", "fuel", "body"], [0, 0, 0, 0]]],
    ["assertTrue",  ["unit hitpoints include HitHead and HitLegs", { private _h = (getAllHitPointsDamage _u)#0; ("HitHead" in _h) && { "HitLegs" in _h } }]],
    ["assertEqual", ["setDamage sets every hitpoint", { _v setDamage 0.4; (getAllHitPointsDamage _v)#2 }], [0.4, 0.4, 0.4, 0.4]],
    ["assertEqual", ["setDamage array form", { _v setDamage [0.3, false]; damage _v }], 0.3],
    ["assertEqual", ["setHitPointDamage is read back", { _v setHitPointDamage ["HitEngine", 0.7]; [_v getHitPointDamage "HitEngine", _v getHitPointDamage "hitengine", damage _v] }], [0.7, 0.7, 0]],
    ["assertEqual", ["getHitPointDamage of an unknown hitpoint", { _v getHitPointDamage "HitRotor" }], 0],
    ["assertEqual", ["setHit by selection", { _v setHit ["fuel", 0.2]; [_v getHit "fuel", _v getHitPointDamage "HitFuel"] }], [0.2, 0.2]],
    ["assertNil",   ["getHit of an unknown selection", { _v getHit "rotor" }]],
    ["assertEqual", ["setHitIndex/getHitIndex", { _v setHitIndex [1, 0.6]; [_v getHitIndex 1, _v getHitPointDamage "HitEngine"] }], [0.6, 0.6]],
    ["assertFalse", ["a destroyed hull kills the vehicle", { _v setHitPointDamage ["HitHull", 1]; alive _v }]],
    ["assertFalse", ["a destroyed head kills the unit", { _u setHitPointDamage ["HitHead", 1]; alive _u }]],
    ["assertTrue",  ["canMove", { canMove _v && canMove _u }]],
    ["assertFalse", ["a destroyed engine cannot move", { _v setHitPointDamage ["HitEngine", 1]; canMove _v }]],
    ["assertFalse", ["destroyed legs cannot move", { _u setHitPointDamage ["HitLegs", 1]; canMove _u }]],
    ["assertFalse", ["the dead cannot move", { _u setDamage 1; canMove _u }]],
    ["assertEqual", ["setDamage 0 repairs hitpoints when the damage stays 0", {
        _v setHitPointDamage ["HitEngine", 1];
        private _before = [damage _v, canMove _v];
        _v setDamage 0;
        [_before, _v getHitPointDamage "HitEngine", canMove _v]
    }], [[0, false], 0, true]],
    ["assertEqual", ["setDamage 0 heals hit legs", {
        _u setHitPointDamage ["HitLegs", 1];
        _u setDamage 0;
        [_u getHitPointDamage "HitLegs", canMove _u]
    }], [0, true]],
    ["assertEqual", ["a setDamage round trip without a read in between repairs", {
        _v setHitPointDamage ["HitEngine", 1];
        _v setDamage 0.5;
        _v setDamage 0;
        [_v getHitPointDamage "HitEngine", canMove _v]
    }], [0, true]],
    ["assertEqual", ["the setDamage array form repairs hitpoints too", {
        _v setHitPointDamage ["HitFuel", 0.8];
        _v setDamage [0, false];
        _v getHitPointDamage "HitFuel"
    }], 0],
    ["assertEqual", ["setDamage before the first hitpoint read sets every hitpoint", {
        private _w = "B_MRAP_01_F" createVehicle [50, 50, 0];
        _w setDamage 0.25;
        private _r = (getAllHitPointsDamage _w)#2;
        deleteVehicle _w;
        _r
    }], [0.25, 0.25, 0.25, 0.25]],
    ["assertEqual", ["a fatal hit leaves the other hitpoints alone", {
        _v setHitPointDamage ["HitHull", 1];
        [alive _v, _v getHitPointDamage "HitEngine"]
    }], [false, 0]],

    // ---- animation sources
    ["assertEqual", ["animationPhase defaults to 0", { _v animationPhase "door_1" }], 0],
    ["assertEqual", ["animate reaches its phase at once", { _v animate ["door_1", 1]; _v animationPhase "door_1" }], 1],
    ["assertEqual", ["animateSource", { _v animateSource ["Hide_Cover", 0.5, true]; _v animationSourcePhase "Hide_Cover" }], 0.5],
    ["assertEqual", ["animateDoor", { _v animateDoor ["Door_1_source", 1]; _v doorPhase "Door_1_source" }], 1],
    ["assertEqual", ["animation names are case-insensitive", { _v animate ["Door_1", 0.3]; _v animationPhase "DOOR_1" }], 0.3]
]
