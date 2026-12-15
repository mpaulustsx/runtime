// The units side table (ops_units.cpp) kept the state of every object and
// group it ever saw: netids are never reused, so each spawn and despawn
// cycle leaked it. The two loops used to take about 500 MB and 750 MB.
for "_i" from 1 to 200000 do {
    private _v = "B_MRAP_01_F" createVehicle [0, 0, 0];
    fullCrew _v;
    getAllHitPointsDamage _v;
    deleteVehicle _v;
};
for "_i" from 1 to 200000 do {
    private _g = createGroup west;
    private _u = _g createUnit ["B_Soldier_F", [0, 0, 0], [], 0, "NONE"];
    _g addWaypoint [[100, 0, 0], 0];
    getAllHitPointsDamage _u;
    deleteVehicle _u;
    deleteGroup _g;
};
diag_log ["done", count vehicles, count allGroups];
