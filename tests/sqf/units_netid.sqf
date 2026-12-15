// netId / objectFromNetId / groupFromNetId and flag textures (ops_units.cpp).
// Net ids read "2:<n>" (created by this machine, the server); objects and
// groups share one counter, so no two of them ever have the same id.
[
    ["setup", {
        private _g = createGroup west;
        private _u = _g createUnit ["B_Soldier_F", [0,0,0], [], 0, "NONE"];
        private _v = "Flag_NATO_F" createVehicle [10,10,0];
        [] call _this;
    }],

    // ---- netId
    ["assertEqual", ["null objects and groups are 0:0", { [netId objNull, netId grpNull] }], ["0:0", "0:0"]],
    ["assertTrue", ["netId reads creator:id", {
        private _parts = (netId _u) splitString ":";
        count _parts == 2 && { _parts # 0 == "2" } && { parseNumber (_parts # 1) > 0 }
    }]],
    ["assertTrue", ["netId is stable", { netId _u == netId _u && { netId _g == netId _g } }]],
    ["assertTrue", ["objects and groups never share an id", {
        private _ids = [netId _u, netId _v, netId _g, netId (createGroup east)];
        count (_ids arrayIntersect _ids) == 4
    }]],
    ["assertTrue", ["objectFromNetId round-trips", { objectFromNetId (netId _u) isEqualTo _u && { objectFromNetId (netId _v) isEqualTo _v } }]],
    ["assertTrue", ["groupFromNetId round-trips", { groupFromNetId (netId _g) isEqualTo _g }]],
    ["assertTrue", ["0:0 gives the null object and group", { isNull objectFromNetId "0:0" && { isNull groupFromNetId "0:0" } }]],
    ["assertTrue", ["an id of the other kind gives null", { isNull objectFromNetId (netId _g) && { isNull groupFromNetId (netId _u) } }]],
    ["assertTrue", ["unknown and malformed ids give null", {
        isNull objectFromNetId "2:999999" && { isNull objectFromNetId "" } && { isNull objectFromNetId "garbage" }
        && { isNull objectFromNetId "1:1" } && { isNull groupFromNetId "2:x" } && { isNull groupFromNetId "2:" }
    }]],
    ["assertTrue", ["a deleted object's id names nothing any more", {
        private _o = "Land_Wall_F" createVehicle [0,0,0];
        private _id = netId _o;
        deleteVehicle _o;
        isNull objectFromNetId _id
    }]],
    ["assertTrue", ["a deleted group's id names nothing any more", {
        private _dg = createGroup civilian;
        private _id = netId _dg;
        deleteGroup _dg;
        isNull groupFromNetId _id
    }]],
    ["assertTrue", ["ids are never reused", {
        private _o = "Land_Wall_F" createVehicle [0,0,0];
        private _old = netId _o;
        deleteVehicle _o;
        private _new = netId ("Land_Wall_F" createVehicle [0,0,0]);
        _old != _new
    }]],
    ["assertTrue", ["netId is kept when the unit changes group", {
        private _id = netId _u;
        [_u] joinSilent (createGroup east);
        netId _u == _id && { objectFromNetId _id isEqualTo _u }
    }]],

    // ---- flags
    ["assertEqual", ["flagTexture is empty until set", { flagTexture _v }], ""],
    ["assertEqual", ["setFlagTexture is read back by flagTexture", { _v setFlagTexture "\A3\Data_F\Flags\Flag_nato_CO.paa"; flagTexture _v }], "\A3\Data_F\Flags\Flag_nato_CO.paa"],
    ["assertEqual", ["setFlagTexture replaces the texture", { _v setFlagTexture "a.paa"; _v setFlagTexture "b.paa"; flagTexture _v }], "b.paa"],
    ["assertEqual", ["setFlagTexture with an empty texture clears it", { _v setFlagTexture "a.paa"; _v setFlagTexture ""; flagTexture _v }], ""],
    ["assertEqual", ["flagTexture of objNull is empty", { flagTexture objNull }], ""],
    ["assertNil", ["setFlagTexture on objNull is ignored", { objNull setFlagTexture "a.paa" }]]
]
