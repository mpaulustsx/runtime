// lockWP and enableGunLights in the forms Vindicta uses: stored only, but
// each one must run without a warning (they used to hit the NOT
// IMPLEMENTED stub). A unit or vehicle means its group.
private _g = createGroup west;
private _u = _g createUnit ["B_Soldier_F", [0, 0, 0], [], 0, "NONE"];
private _v = "B_MRAP_01_F" createVehicle [10, 10, 0];
_u moveInDriver _v;
_u lockWP false;
_v lockWP true;
_g lockWP false;
_g enableGunLights "forceOn";
_u enableGunLights "auto";
_v enableGunLights "ForceOff";
_g enableGunLights true;
_u enableGunLights false;
diag_log "valid forms done";
