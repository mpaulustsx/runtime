// lockWP and enableGunLights with targets or modes they cannot use: a
// warning each, then the script carries on.
objNull lockWP true;
grpNull enableGunLights "Auto";
private _agent = createAgent ["C_man_1", [0, 0, 0], [], 0, "NONE"];
_agent lockWP true;
(createGroup west) enableGunLights "dim";
diag_log "invalid forms done";
