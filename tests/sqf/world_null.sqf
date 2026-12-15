// objNull, grpNull and locationNull. Arma raises no script error for these
// and returns a default; an error here stops the calling script, which is
// how Vindicta's tests found them (e.g. `vehicle leader _hG getDir _pos`
// for a group without units).
[
    ["assertEqual", ["distance and distance2D with objNull are 1e10", {
        private _a = "Box_F" createVehicle [7000, 7000, 0];
        private _r = [
            objNull distance _a, _a distance objNull, objNull distance objNull,
            objNull distance [1, 2, 3], [1, 2, 3] distance objNull,
            objNull distance2D _a, _a distance2D objNull, objNull distance2D objNull,
            objNull distance2D [1, 2], [1, 2] distance2D objNull
        ] apply { _x == 1e10 };
        deleteVehicle _a;
        _r
    }], [true, true, true, true, true, true, true, true, true, true]],
    ["assertEqual", ["vehicle objNull is objNull", {
        isNull vehicle objNull
    }], true],
    ["assertEqual", ["getDir with objNull is 0", {
        private _a = "Box_F" createVehicle [7000, 7000, 0];
        _a setDir 90;
        private _r = [getDir objNull, direction objNull, objNull getDir _a, _a getDir objNull, objNull getDir [1, 2, 0], [1, 2, 0] getDir objNull];
        deleteVehicle _a;
        _r
    }], [0, 0, 0, 0, 0, 0]],
    ["assertEqual", ["the Vindicta watch-position line on a group without units", {
        private _hG = createGroup west;
        private _r = vehicle leader _hG getDir [100, 100, 0];
        deleteGroup _hG;
        _r
    }], 0],
    ["assertEqual", ["units of grpNull, objNull and a unit without a group are []", {
        private _agent = createAgent ["C_man_1", [7000, 7000, 0], [], 0, "NONE"];
        private _r = [units grpNull, units objNull, units _agent, units group objNull];
        deleteVehicle _agent;
        _r
    }], [[], [], [], []]],
    ["assertEqual", ["object getters with objNull return Arma's defaults", {
        [
            getPos objNull, position objNull, getPosATL objNull, velocity objNull,
            damage objNull, getDammage objNull, crew objNull,
            isNull objectParent objNull, isNull driver objNull, isNull gunner objNull, isNull commander objNull,
            vehicleVarName objNull,
            boundingBoxReal objNull, boundingCenter objNull,
            nearestObjects [objNull, [], 100]
        ]
    }], [[0, 0, 0], [0, 0, 0], [0, 0, 0], [0, 0, 0], 0, 0, [], true, true, true, true, "", [[0, 0, 0], [0, 0, 0], 0], [0, 0, 0], []]],
    ["assertEqual", ["in with objNull is false", {
        private _veh = "B_Truck_01_transport_F" createVehicle [7000, 7000, 0];
        private _unit = (createGroup west) createUnit ["B_Soldier_F", [7000, 7000, 0], [], 0, "NONE"];
        private _r = [objNull in _veh, _unit in objNull, objNull in objNull];
        deleteVehicle _unit;
        deleteVehicle _veh;
        _r
    }], [false, false, false]],
    ["assertEqual", ["object setters with objNull do nothing", {
        objNull setDamage 1;
        objNull setVehicleVarName "x";
        true
    }], true],
    ["assertEqual", ["group commands with grpNull return Arma's defaults", {
        deleteGroup grpNull;
        grpNull setVariable ["a", 1];
        [groupId grpNull, side grpNull, allVariables grpNull, isNil { grpNull getVariable "a" }]
    }], ["", sideUnknown, [], true]],
    ["assertEqual", ["location getters with locationNull return Arma's defaults", {
        [getPos locationNull, position locationNull, type locationNull]
    }], [[0, 0, 0], [0, 0, 0], ""]]
]
