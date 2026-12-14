// setVehiclePosition and selectionNames on the flat, empty headless world.
// No models are loaded and nothing blocks a spot, so setVehiclePosition
// only picks the position (or a marker), adds a random offset inside the
// placement radius and puts the object upright on the ground.
[
    // = = = setVehiclePosition = = =
    ["assertEqual", ["exact position with radius 0, on the ground", {
        private _o = "Box_F" createVehicle [0, 0, 0];
        private _ok = _o setVehiclePosition [[100, 200, 35], [], 0];
        private _r = [_ok, getPosATL _o];
        deleteVehicle _o;
        _r
    }], [true, [100, 200, 0]]],
    ["assertEqual", ["an object as position", {
        private _a = "Box_F" createVehicle [300, 400, 0];
        private _o = "Box_F" createVehicle [0, 0, 0];
        _o setVehiclePosition [_a, [], 0, "CAN_COLLIDE"];
        private _r = getPosATL _o;
        deleteVehicle _o;
        deleteVehicle _a;
        _r
    }], [300, 400, 0]],
    ["assertTrue", ["random offset stays inside the placement radius", {
        private _o = "Box_F" createVehicle [0, 0, 0];
        private _ok = true;
        private _moved = false;
        for "_i" from 1 to 50 do {
            _o setVehiclePosition [[500, 500, 0], [], 10, "NONE"];
            private _p = getPosATL _o;
            if (_p distance2D [500, 500] > 10.001 || {_p select 2 != 0}) then { _ok = false };
            if (_p distance2D [500, 500] > 0.001) then { _moved = true };
        };
        deleteVehicle _o;
        _ok && _moved
    }]],
    ["assertTrue", ["the position or a listed marker, picked at random; missing markers are skipped", {
        createMarker ["svp_test_marker", [2000, 3000, 0]];
        private _o = "Box_F" createVehicle [0, 0, 0];
        private _seen = [];
        for "_i" from 1 to 40 do {
            _o setVehiclePosition [[10, 20, 0], ["svp_test_marker", "svp_no_such_marker"], 0];
            _seen pushBackUnique (getPosATL _o);
        };
        deleteVehicle _o;
        deleteMarker "svp_test_marker";
        (count _seen == 2) && {[10, 20, 0] in _seen} && {[2000, 3000, 0] in _seen}
    }]],
    ["assertEqual", ["upright with the heading kept", {
        private _o = "Box_F" createVehicle [0, 0, 0];
        _o setDir 90;
        _o setVectorUp [0.5, 0, 0.5];
        _o setVehiclePosition [[50, 60, 0], [], 0, "NONE"];
        private _r = [(vectorUp _o) apply { round (_x * 1000) }, (vectorDir _o) apply { round (_x * 1000) }, round getDir _o];
        deleteVehicle _o;
        _r
    }], [[0, 0, 1000], [1000, 0, 0], 90]],
    ["assertEqual", ['"" and lower case special values', {
        private _o = "Box_F" createVehicle [0, 0, 0];
        private _r = [_o setVehiclePosition [[1, 2, 3], [], 0, ""], getPosATL _o, _o setVehiclePosition [[4, 5, 6], [], 0, "can_collide"], getPosATL _o];
        deleteVehicle _o;
        _r
    }], [true, [1, 2, 0], true, [4, 5, 0]]],
    ["assertEqual", ["FLY without an air vehicle config stays on the ground", {
        private _o = "B_Heli_Light_01_F" createVehicle [0, 0, 0];
        _o setVehiclePosition [[7, 8, 0], [], 0, "FLY"];
        private _r = getPosATL _o;
        deleteVehicle _o;
        _r
    }], [7, 8, 0]],
    // Vindicta: ActionUnitVehicleUnflip and Action
    ["assertEqual", ["Vindicta unflip form", {
        private _hO = "Box_F" createVehicle [0, 0, 0];
        _hO setPosATL [250, 250, 4];
        _hO setVectorUp [0, 0, -1];
        _hO setVehiclePosition [[(getPos _hO) select 0, (getPos _hO) select 1, 0], [], 10, "NONE"];
        private _r = [(vectorUp _hO) apply { round (_x * 1000) }, (getPosATL _hO) select 2, (getPosATL _hO) distance2D [250, 250] <= 10.001];
        deleteVehicle _hO;
        _r
    }], [[0, 0, 1000], 0, true]],
    ["assertEqual", ["Vindicta CAN_COLLIDE form", {
        private _hO = "Box_F" createVehicle [0, 0, 0];
        private _tgtPos = [40, 50, 0];
        private _ok = _hO setVehiclePosition  [_tgtPos, [], 5, "CAN_COLLIDE"];
        private _r = [_ok, (getPosATL _hO) distance2D _tgtPos <= 5.001];
        deleteVehicle _hO;
        _r
    }], [true, true]],
    ["assertEqual", ["objNull and a null position object give false", {
        private _o = "Box_F" createVehicle [10, 10, 0];
        private _r = [objNull setVehiclePosition [[1, 2, 0], [], 0], _o setVehiclePosition [objNull, [], 0], getPosATL _o];
        deleteVehicle _o;
        _r
    }], [false, false, [10, 10, 0]]],
    ["assertException", ["too few elements", { player setVehiclePosition [[1, 2, 0], []] }]],
    // = = = selectionNames = = =
    ["assertEqual", ["selectionNames: no models, no selections", {
        private _o = "Box_F" createVehicle [0, 0, 0];
        private _r = [selectionNames _o, _o selectionNames "Memory", _o selectionNames 1e15, selectionNames objNull];
        deleteVehicle _o;
        _r
    }], [[], [], [], []]],
    ["assertEqual", ["Vindicta JNG forEach over selectionNames runs nothing", {
        private _center = "Box_F" createVehicle [0, 0, 0];
        private _n = 0;
        { _n = _n + 1 } forEach selectionNames _center;
        deleteVehicle _center;
        _n
    }], 0]
]
