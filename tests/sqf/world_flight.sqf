// flyInHeight (ops_world.cpp). No AI flies here: the altitude is stored and
// setVehiclePosition "FLY" lifts a crewed aircraft to it. The test objects
// have no config (the classname check is off), so an object counts as an
// aircraft for "FLY" once a script gave it a flyInHeight.
[
    ["setup", {
        private _u = (createGroup west) createUnit ["B_Pilot_F", [0,0,0], [], 0, "NONE"];
        private _h = "B_Heli_Light_01_F" createVehicle [0,0,0];
        [] call _this;
    }],

    ["assertEqual", ["FLY lifts a crewed vehicle to its flyInHeight", {
        _u moveInDriver _h;
        _h flyInHeight 80;
        _h setVehiclePosition [[100, 200, 0], [], 0, "FLY"];
        getPosATL _h
    }], [100, 200, 80]],
    ["assertEqual", ["the array form sets the altitude too", {
        _u moveInDriver _h;
        _h flyInHeight [35, true];
        _h setVehiclePosition [[0, 0, 0], [], 0, "FLY"];
        (getPosATL _h) # 2
    }], 35],
    ["assertEqual", ["a later flyInHeight replaces the altitude", {
        _u moveInDriver _h;
        _h flyInHeight 80;
        _h flyInHeight [150, false];
        _h setVehiclePosition [[0, 0, 0], [], 0, "FLY"];
        (getPosATL _h) # 2
    }], 150],
    ["assertEqual", ["flyInHeight 0 keeps the aircraft on the ground", {
        _u moveInDriver _h;
        _h flyInHeight 0;
        _h setVehiclePosition [[0, 0, 0], [], 0, "FLY"];
        (getPosATL _h) # 2
    }], 0],
    ["assertEqual", ["an empty aircraft is not lifted", {
        _h flyInHeight 80;
        _h setVehiclePosition [[0, 0, 0], [], 0, "FLY"];
        (getPosATL _h) # 2
    }], 0],
    ["assertEqual", ["NONE ignores the flyInHeight", {
        _u moveInDriver _h;
        _h flyInHeight 80;
        _h setVehiclePosition [[0, 0, 0], [], 0, "NONE"];
        (getPosATL _h) # 2
    }], 0],
    ["assertEqual", ["without a flyInHeight and without config FLY stays on the ground", {
        _u moveInDriver _h;
        _h setVehiclePosition [[0, 0, 0], [], 0, "FLY"];
        (getPosATL _h) # 2
    }], 0],
    ["assertNil", ["flyInHeight returns nothing", { _h flyInHeight 50 }]],
    ["assertNil", ["flyInHeight on objNull is ignored", { objNull flyInHeight 50 }]]
]
