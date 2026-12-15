// createVehicleCrew (ops_units.cpp). Without the classname check the test
// vehicles have no config: they get the default layout (driver, gunner [0],
// commander [0,0], 8 cargo seats), their side comes from the B_/O_/I_ class
// prefix and the crewman is the side's usual one. The config side (crew
// class, hasDriver, hasGunner, dontCreateAI, FFV turrets) is at the bottom;
// it needs the classname check (sqfvm -c) to attach configs to objects.
configparse__ '
class CfgVehicles
{
    class test_crewman { side = 0; };
    class test_apc
    {
        side = 0;
        crew = "test_crewman";
        hasDriver = 1;
        transportSoldier = 4;
        class Turrets
        {
            class MainTurret { primaryGunner = 1; class Turrets { class CommanderTurret { primaryObserver = 1; }; }; };
            class LoaderTurret { dontCreateAI = 1; };
            class EmptyTurret { hasGunner = 0; };
            class CargoTurret_01 { isPersonTurret = 1; };
        };
    };
    class test_static { side = 1; crew = "test_crewman"; hasDriver = 0; class Turrets { class MainTurret { primaryGunner = 1; }; }; };
    class test_drone { side = 1; crew = "test_crewman"; dontCreateAI = 1; class Turrets {}; };
};
';
// The config layout of test_apc has 10 seats, the default one 11.
crew_objects_have_config = count fullCrew ["test_apc" createVehicle [0, 0, 0], "", true] == 10;
[
    ["setup", {
        private _v = "B_MRAP_01_F" createVehicle [10, 20, 0];
        [] call _this;
    }],
    ["assertTrue", ["driver, gunner and commander in a new group of the vehicle's side", {
        private _g = createVehicleCrew _v;
        (_g isEqualType grpNull) && { !isNull _g } && { side _g == west }
            && { units _g isEqualTo [driver _v, gunner _v, commander _v] }
            && { count crew _v == 3 } && { !isNull driver _v } && { !isNull gunner _v } && { !isNull commander _v }
    }]],
    ["assertEqual", ["crew class, ranks and leader", {
        private _g = createVehicleCrew _v;
        [typeOf driver _v, typeOf gunner _v, rank driver _v, rank gunner _v, rank commander _v, leader _g isEqualTo driver _v]
    }], ["B_crew_F", "B_crew_F", "LIEUTENANT", "SERGEANT", "SERGEANT", true]],
    ["assertTrue", ["no cargo, seated at the vehicle, not added to the group's vehicles", {
        private _g = createVehicleCrew _v;
        ({ (_x select 1) == "cargo" } count fullCrew _v == 0)
            && { (crew _v) findIf { !(vehicle _x isEqualTo _v) || { getPos _x distance2D [10, 20] > 0.01 } } == -1 }
            && { assignedVehicles _g isEqualTo [] }
            && { assignedVehicleRole driver _v isEqualTo ["Driver"] }
    }]],
    ["assertEqual", ["the side follows the class prefix", {
        [
            side createVehicleCrew ("O_MRAP_02_F" createVehicle [0, 0, 0]),
            side createVehicleCrew ("I_MRAP_03_F" createVehicle [0, 0, 0]),
            side createVehicleCrew ("C_Offroad_01_F" createVehicle [0, 0, 0]),
            typeOf driver (vehicle leader createVehicleCrew ("O_MRAP_02_F" createVehicle [0, 0, 0])),
            typeOf driver (vehicle leader createVehicleCrew ("C_Offroad_01_F" createVehicle [0, 0, 0]))
        ]
    }], [east, resistance, civilian, "O_crew_F", "C_man_1"]],
    ["assertTrue", ["an occupied vehicle gets only the missing crew, in its crew's group", {
        private _g = createGroup independent;
        private _u = _g createUnit ["I_Soldier_F", [0, 0, 0], [], 0, "NONE"];
        _u moveInGunner _v;
        private _r = createVehicleCrew _v;
        (_r isEqualTo _g) && { gunner _v isEqualTo _u } && { count units _g == 3 } && { leader _g isEqualTo _u }
            && { side driver _v == independent } && { count crew _v == 3 }
    }]],
    ["assertTrue", ["a fully crewed vehicle gets nobody new and returns its group", {
        private _g = createVehicleCrew _v;
        private _before = allUnits;
        private _r = createVehicleCrew _v;
        (_r isEqualTo _g) && { allUnits isEqualTo _before } && { count crew _v == 3 }
    }]],
    ["assertTrue", ["group form: the crew joins the given group", {
        private _g = createGroup east;
        private _u = _g createUnit ["O_Soldier_F", [0, 0, 0], [], 0, "NONE"];
        private _r = _g createVehicleCrew _v;
        (_r isEqualTo _g) && { units _g isEqualTo [_u, driver _v, gunner _v, commander _v] } && { leader _g isEqualTo _u }
            && { typeOf driver _v == "O_crew_F" } && { rank driver _v == "LIEUTENANT" }
    }]],
    ["assertTrue", ["side form: a new group of that side", {
        private _r = east createVehicleCrew _v;
        (side _r == east) && { units _r isEqualTo [driver _v, gunner _v, commander _v] } && { typeOf gunner _v == "O_crew_F" }
    }]],
    ["assertEqual", ["the binary forms return grpNull when nobody is needed", {
        createVehicleCrew _v;
        private _groups = count allGroups;
        [isNull ((createGroup west) createVehicleCrew _v), isNull (east createVehicleCrew _v), count allGroups - _groups]
    }], [true, true, 1]],
    ["assertTrue", ["a dead crewman still holds his seat", {
        createVehicleCrew _v;
        private _d = driver _v;
        _d setDamage 1;
        createVehicleCrew _v;
        (driver _v isEqualTo _d) && { count crew _v == 3 }
    }]],
    ["assertEqual", ["null and non-vehicle arguments give grpNull", {
        private _u = (createGroup west) createUnit ["B_Soldier_F", [0, 0, 0], [], 0, "NONE"];
        private _units = count allUnits;
        [
            isNull createVehicleCrew objNull,
            isNull createVehicleCrew _u,
            isNull (grpNull createVehicleCrew _v),
            isNull (west createVehicleCrew objNull),
            count allUnits - _units
        ]
    }], [true, true, true, true, 0]],

    // ---- with config (sqfvm -c): crew class, hasDriver, hasGunner, dontCreateAI, FFV
    ["assertTrue", ["config: crew class and side, crewed turrets only", {
        if (!crew_objects_have_config) exitWith { true };
        private _a = "test_apc" createVehicle [0, 0, 0];
        private _g = createVehicleCrew _a;
        (side _g == east) && { (crew _a) findIf { typeOf _x != "test_crewman" } == -1 }
            && { (fullCrew _a apply { [_x select 1, _x select 3] }) isEqualTo [["driver", []], ["gunner", [0]], ["commander", [0, 0]]] }
            && { count fullCrew [_a, "", true] == 10 }
    }]],
    ["assertTrue", ["config: no driver seat (hasDriver 0), no AI (dontCreateAI)", {
        if (!crew_objects_have_config) exitWith { true };
        private _s = "test_static" createVehicle [0, 0, 0];
        private _d = "test_drone" createVehicle [0, 0, 0];
        private _g = createVehicleCrew _s;
        (side _g == west) && { isNull driver _s } && { !isNull gunner _s } && { count crew _s == 1 }
            && { isNull createVehicleCrew _d } && { crew _d isEqualTo [] }
    }]]
]
