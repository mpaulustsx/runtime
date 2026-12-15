// A placement radius below 0.5 made createUnit, createVehicle and
// createAgent compute std::rand() % 0 and kill the VM with SIGFPE.
private _g = createGroup west;
private _u = _g createUnit ["B_Soldier_F", [0, 0, 0], [], 0.3, "NONE"];
private _v = createVehicle ["B_MRAP_01_F", [0, 0, 0], [], 0.3, "NONE"];
private _a = createAgent ["C_man_1", [0, 0, 0], [], 0.25, "NONE"];
private _within = [[_u, 0.3], [_v, 0.3], [_a, 0.25]] findIf { (_x#0) distance2D [0, 0, 0] > (_x#1) + 0.001 } == -1;
diag_log ["placed", !isNull _u, !isNull _v, !isNull _a, _within];
