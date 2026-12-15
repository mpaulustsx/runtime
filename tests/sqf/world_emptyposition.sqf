// findEmptyPosition on the flat headless world. No models are loaded: an
// object blocks the circle around its boundingBox approximation (vehicle
// 5 x 8 m, so 4.717 m; man 0.6 x 0.6 m, so 0.424 m). Candidates lie on
// rings 1 m apart around the center, clockwise from north, so the first
// free spot north of a blocker is found first. Every test uses its own
// spot of the map, as objects outlive the test that made them.
[
    ["assertEqual", ["an empty spot is the center itself, on the ground", { [1000, 1000] findEmptyPosition [0, 10] }], [1000, 1000, 0]],
    ["assertEqual", ["the z of the center is ignored", { [1000, 1000, 50] findEmptyPosition [5, 10, "B_MRAP_01_F"] }], [1000, 1000, 0]],
    ["assertEqual", ["negative distances search the center only", { [1000, 1000] findEmptyPosition [-5, -5] }], [1000, 1000, 0]],
    ["assertEqual", ["a point next to a vehicle", {
        private _v = "B_MRAP_01_F" createVehicle [1100, 1000, 0];
        private _r = [1100, 1000] findEmptyPosition [0, 10];
        deleteVehicle _v;
        _r
    }], [1100, 1005, 0]],
    ["assertEqual", ["the wanted area radius keeps its distance", {
        private _v = "B_MRAP_01_F" createVehicle [1200, 1000, 0];
        private _r = [1200, 1000] findEmptyPosition [2, 10];
        deleteVehicle _v;
        _r
    }], [1200, 1007, 0]],
    ["assertEqual", ["a vehicle type needs room for its own footprint", {
        private _v = "B_MRAP_01_F" createVehicle [1300, 1000, 0];
        private _r = [1300, 1000] findEmptyPosition [0, 20, "B_Heli_Light_01_F"];
        deleteVehicle _v;
        _r
    }], [1300, 1010, 0]],
    ["assertEqual", ["a bigger area radius wins over the vehicle footprint", {
        private _v = "B_MRAP_01_F" createVehicle [1400, 1000, 0];
        private _r = [1400, 1000] findEmptyPosition [8, 20, "B_Heli_Light_01_F"];
        deleteVehicle _v;
        _r
    }], [1400, 1013, 0]],
    ["assertEqual", ["a unit is a small obstacle", {
        private _u = (createGroup west) createUnit ["B_Soldier_F", [1500, 1000, 0], [], 0, "CAN_COLLIDE"];
        private _r = [1500, 1000] findEmptyPosition [0, 10];
        deleteVehicle _u;
        _r
    }], [1500, 1001, 0]],
    ["assertEqual", ["nothing free within maxDistance gives []", {
        private _v = "B_MRAP_01_F" createVehicle [1600, 1000, 0];
        private _r = [[1600, 1000] findEmptyPosition [0, 3], [1600, 1000] findEmptyPosition [0, 0, "B_MRAP_01_F"]];
        deleteVehicle _v;
        _r
    }], [[], []]],
    ["assertEqual", ["[0, 0] checks the exact position", {
        private _v = "B_MRAP_01_F" createVehicle [1700, 1000, 0];
        private _r = [[1700, 1020] findEmptyPosition [0, 0, "B_MRAP_01_F"], [1700, 1009] findEmptyPosition [0, 0, "B_MRAP_01_F"]];
        deleteVehicle _v;
        _r
    }], [[1700, 1020, 0], []]],
    ["assertEqual", ["deleting the obstacle frees the spot", {
        private _v = "B_MRAP_01_F" createVehicle [1800, 1000, 0];
        private _a = [1800, 1000] findEmptyPosition [0, 0];
        deleteVehicle _v;
        [_a, [1800, 1000] findEmptyPosition [0, 0]]
    }], [[], [1800, 1000, 0]]],
    ["assertEqual", ["wrecks still block", {
        private _v = "B_MRAP_01_F" createVehicle [1900, 1000, 0];
        _v setDamage 1;
        private _r = [1900, 1000] findEmptyPosition [0, 0];
        deleteVehicle _v;
        _r
    }], []],
    ["assertEqual", ["moving objects are ignored", {
        private _v = "B_MRAP_01_F" createVehicle [2000, 1000, 0];
        _v setVelocity [0, 5, 0];
        private _r = [2000, 1000] findEmptyPosition [0, 0];
        deleteVehicle _v;
        _r
    }], [2000, 1000, 0]],
    ["assertTrue", ["the nearest free spot clear of every obstacle, east of north first", {
        private _a = "B_MRAP_01_F" createVehicle [2100, 1000, 0];
        private _b = "B_MRAP_01_F" createVehicle [2100, 1005, 0];
        private _p = [2100, 1000] findEmptyPosition [0, 20];
        deleteVehicle _a;
        deleteVehicle _b;
        count _p == 3 && {_p distance2D [2100, 1000] >= 4.717} && {_p distance2D [2100, 1005] >= 4.717}
            && {_p distance2D [2100, 1000] <= 6} && {(_p select 0) > 2100}
    }]],
    ["assertTrue", ["a vehicle created at the result does not overlap the others", {
        private _vs = [[2200, 1000, 0], [2205, 1003, 0], [2195, 1004, 0], [2200, 994, 0]] apply { "B_MRAP_01_F" createVehicle _x };
        private _p = [2200, 1000] findEmptyPosition [0, 30, "B_MRAP_01_F"];
        private _ok = count _p == 3 && {_vs findIf { (getPos _x) distance2D _p < 9.43 } == -1};
        { deleteVehicle _x } forEach _vs;
        _ok
    }]],
    ["assertEqual", ["outside the world the center comes back as it is", {
        private _v = "B_MRAP_01_F" createVehicle [-100, 50, 0];
        private _r = [[-100, 50] findEmptyPosition [0, 10], [-100, 50, 7] findEmptyPosition [0, 10]];
        deleteVehicle _v;
        _r
    }], [[-100, 50, 0], [-100, 50, 7]]],
    ["assertException", ["too few elements", { [1000, 1000] findEmptyPosition [0] }]],
    ["assertException", ["the vehicle type is a string", { [1000, 1000] findEmptyPosition [0, 5, 3] }]]
]
