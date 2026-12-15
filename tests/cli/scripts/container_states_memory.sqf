// Replacing a unit's uniform and asking for its container leaves the
// replaced container's state behind in the inventory side table. Those
// must be swept: 200000 rounds used to take about 390 MB.
private _g = createGroup west;
"B_Soldier_F" createUnit [[0, 0, 0], _g];
private _u = (units _g) select 0;
for "_i" from 1 to 200000 do {
    _u forceAddUniform "U_B_CombatUniform_mcam";
    uniformContainer _u;
};
diag_log "done";
