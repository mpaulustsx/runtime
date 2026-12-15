// Waypoints (ops_units.cpp). As in Arma, every group starts with waypoint 0 at its
// leader's position and currentWaypoint 1. No AI walks them, so nothing completes.
[
    ["setup", {
        private _g = createGroup west;
        private _u = _g createUnit ["B_Soldier_F", [3,4,0], [], 0, "NONE"];
        [] call _this;
    }],

    ["assertEqual", ["a new group has waypoint 0", { count waypoints _g }], 1],
    ["assertTrue",  ["waypoints are [group, index] pairs", { waypoints _g isEqualTo [[_g, 0]] }]],
    ["assertTrue",  ["waypoints of a unit are its group's", { waypoints _u isEqualTo waypoints _g }]],
    ["assertEqual", ["waypoint 0 sits at the leader", { waypointPosition [_g, 0] }], [3,4,0]],
    ["assertEqual", ["currentWaypoint starts at 1", { currentWaypoint _g }], 1],
    ["assertTrue",  ["addWaypoint returns [group, index]", { (_g addWaypoint [[100,100,0], 0]) isEqualTo [_g, 1] }]],
    ["assertEqual", ["addWaypoint places the waypoint on center", { private _wp = _g addWaypoint [[100,200,5], 50]; waypointPosition _wp }], [100,200,5]],
    ["assertEqual", ["addWaypoint accepts 2D positions and objects", {
        private _a = _g addWaypoint [[7,8], 0];
        private _b = _g addWaypoint [_u, 0];
        [waypointPosition _a, waypointPosition _b]
    }], [[7,8,0], [3,4,0]]],
    ["assertEqual", ["addWaypoint radius -1 appends", { _g addWaypoint [[1,1,0], -1]; _g addWaypoint [[2,2,0], -1]; count waypoints _g }], 3],
    ["assertEqual", ["addWaypoint with an index inserts", {
        _g addWaypoint [[1,1,0], 0]; _g addWaypoint [[2,2,0], 0];
        _g addWaypoint [[9,9,0], 0, 1];
        (waypoints _g) apply { waypointPosition _x }
    }], [[3,4,0], [9,9,0], [1,1,0], [2,2,0]]],
    ["assertEqual", ["addWaypoint name", { private _wp = _g addWaypoint [[1,1,0], 0, -1, "alpha"]; waypointName _wp }], "alpha"],

    ["assertEqual", ["deleteWaypoint shifts the following waypoints down", {
        _g addWaypoint [[1,1,0], 0]; _g addWaypoint [[2,2,0], 0];
        deleteWaypoint [_g, 1];
        (waypoints _g) apply { waypointPosition _x }
    }], [[3,4,0], [2,2,0]]],
    ["assertEqual", ["Vindicta's clear loop empties the list", {
        _g addWaypoint [[1,1,0], 0]; _g addWaypoint [[2,2,0], 0];
        while {count waypoints _g > 0} do { deleteWaypoint [_g, 0] };
        waypoints _g
    }], []],
    ["assertEqual", ["deleting an invalid waypoint is harmless", { deleteWaypoint [_g, 7]; count waypoints _g }], 1],
    ["assertEqual", ["waypointPosition of an invalid waypoint", { waypointPosition [_g, 9] }], [0,0,0]],

    ["assertEqual", ["setWaypointPosition", { private _wp = _g addWaypoint [[1,1,0], 0]; _wp setWaypointPosition [[5,6,7], 0]; waypointPosition _wp }], [5,6,7]],
    ["assertEqual", ["setWPPos / getWPPos", { private _wp = _g addWaypoint [[1,1,0], 0]; _wp setWPPos [8,9]; getWPPos _wp }], [8,9,0]],

    ["assertEqual", ["setCurrentWaypoint", { _g addWaypoint [[1,1,0], 0]; _g addWaypoint [[2,2,0], 0]; _g setCurrentWaypoint [_g, 2]; currentWaypoint _g }], 2],
    ["assertEqual", ["deleting before the current waypoint keeps pointing at it", {
        _g addWaypoint [[1,1,0], 0]; _g addWaypoint [[2,2,0], 0]; _g setCurrentWaypoint [_g, 2];
        deleteWaypoint [_g, 1];
        waypointPosition [_g, currentWaypoint _g]
    }], [2,2,0]],
    ["assertNil",   ["lockWP is accepted", { _g lockWP true }]],
    ["assertNil",   ["lockWP on a unit is accepted (its group's waypoints)", { (leader _g) lockWP false }]],

    // ---- string attributes
    ["assertEqual", ["waypoint attribute defaults", {
        private _wp = _g addWaypoint [[1,1,0], 0];
        [waypointType _wp, waypointSpeed _wp, waypointBehaviour _wp, waypointCombatMode _wp, waypointFormation _wp, waypointName _wp, waypointDescription _wp, waypointScript _wp]
    }], ["MOVE", "UNCHANGED", "UNCHANGED", "NO CHANGE", "NO CHANGE", "", "", ""]],
    ["assertEqual", ["waypoint attributes are read back", {
        private _wp = _g addWaypoint [[1,1,0], 0];
        _wp setWaypointType "sad";
        _wp setWaypointSpeed "FULL";
        _wp setWaypointBehaviour "COMBAT";
        _wp setWaypointCombatMode "RED";
        _wp setWaypointFormation "LINE";
        _wp setWaypointName "bravo";
        _wp setWaypointDescription "Take the hill";
        _wp setWaypointScript "foo.sqf";
        [waypointType _wp, waypointSpeed _wp, waypointBehaviour _wp, waypointCombatMode _wp, waypointFormation _wp, waypointName _wp, waypointDescription _wp, waypointScript _wp]
    }], ["SAD", "FULL", "COMBAT", "RED", "LINE", "bravo", "Take the hill", "foo.sqf"]],
    ["assertEqual", ["invalid waypoint attributes are ignored", {
        private _wp = _g addWaypoint [[1,1,0], 0];
        _wp setWaypointType "TELEPORT"; _wp setWaypointSpeed "WARP";
        [waypointType _wp, waypointSpeed _wp]
    }], ["MOVE", "UNCHANGED"]],
    ["assertEqual", ["waypointType of an invalid waypoint", { waypointType [_g, 9] }], ""],

    // ---- other attributes
    ["assertEqual", ["waypointStatements default", { waypointStatements (_g addWaypoint [[1,1,0], 0]) }], ["true", ""]],
    ["assertEqual", ["setWaypointStatements", {
        private _wp = _g addWaypoint [[1,1,0], 0];
        _wp setWaypointStatements ["alive this", "hint 'done'"];
        waypointStatements _wp
    }], ["alive this", "hint 'done'"]],
    ["assertEqual", ["setWaypointCompletionRadius", {
        private _wp = _g addWaypoint [[1,1,0], 0];
        private _a = waypointCompletionRadius _wp;
        _wp setWaypointCompletionRadius 25;
        [_a, waypointCompletionRadius _wp]
    }], [0, 25]],
    ["assertEqual", ["setWaypointTimeout", {
        private _wp = _g addWaypoint [[1,1,0], 0];
        private _a = waypointTimeout _wp;
        _wp setWaypointTimeout [1, 2, 3];
        [_a, waypointTimeout _wp]
    }], [[0,0,0], [1,2,3]]],
    ["assertEqual", ["setWaypointHousePosition", {
        private _wp = _g addWaypoint [[1,1,0], 0];
        private _a = waypointHousePosition _wp;
        _wp setWaypointHousePosition 4;
        [_a, waypointHousePosition _wp]
    }], [-1, 4]],
    ["assertEqual", ["setWaypointVisible", {
        private _wp = _g addWaypoint [[1,1,0], 0];
        private _a = waypointVisible _wp;
        _wp setWaypointVisible false;
        [_a, waypointVisible _wp]
    }], [true, false]],
    ["assertEqual", ["waypoints of grpNull", { waypoints grpNull }], []]
]
