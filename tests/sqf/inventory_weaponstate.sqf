// weaponState: [weapon, muzzle, firemode, magazine, ammoCount,
// roundReloadPhase, magazineReloadPhase] of units and vehicle turrets.
// Nothing reloads in the VM, so both phases are 0 - except that
// roundReloadPhase is -1 for a muzzle without a magazine.
configparse__ '
class CfgMagazines
{
    class ws_mag { count = 30; };
    class ws_gl_round { count = 1; };
    class ws_shell { count = 20; };
    class ws_belt { count = 100; };
};
class CfgWeapons
{
    class ws_rifle_base { modes[] = { "Single", "FullAuto" }; };
    class ws_rifle: ws_rifle_base
    {
        type = 1;
        magazines[] = { "ws_mag" };
        muzzles[] = { "this", "ws_gl" };
        class ws_gl { magazines[] = { "ws_gl_round" }; modes[] = { "this" }; };
    };
    class ws_pistol { type = 2; magazines[] = { "ws_mag" }; modes[] = { "Single" }; };
    class ws_cannon { magazines[] = { "ws_shell" }; modes[] = { "player", "close" }; };
    class ws_hmg { magazines[] = { "ws_belt" }; modes[] = { "manual" }; };
};
';
ws_empty = ["", "", "", "", 0, 0, 0];
ws_fnc_unit = {
    private _g = createGroup west;
    "B_Soldier_F" createUnit [[0, 0, 0], _g];
    private _u = (units _g) select 0;
    _u addWeapon "ws_rifle";
    _u addPrimaryWeaponItem "ws_mag";
    _u addPrimaryWeaponItem "ws_gl_round";
    _u addWeapon "ws_pistol";
    _u addHandgunItem "ws_mag";
    _u
};
ws_fnc_tank = {
    private _t = "ws_tank" createVehicle [0, 0, 0];
    _t addWeaponTurret ["ws_cannon", [0]];
    _t addMagazineTurret ["ws_shell", [0], 12];
    _t addWeaponTurret ["ws_hmg", [0, 0]];
    _t addMagazineTurret ["ws_belt", [0, 0]];
    _t
};
[
    // null and empty
    ["assertEqual", { [weaponState objNull, weaponState [objNull, [0]], objNull weaponState "ws_rifle"] }, [ws_empty, ws_empty, ws_empty]],
    ["assertEqual", {
        private _g = createGroup west;
        "B_Soldier_F" createUnit [[0, 0, 0], _g];
        weaponState ((units _g) select 0)
    }, ws_empty],
    ["assertEqual", { weaponState ("ws_tank" createVehicle [0, 0, 0]) }, ws_empty],
    // a unit: the current weapon, its loaded magazine and first fire mode
    ["assertEqual", { weaponState call ws_fnc_unit }, ["ws_rifle", "ws_rifle", "Single", "ws_mag", 30, 0, 0]],
    ["assertEqual", { private _u = call ws_fnc_unit; [currentWeapon _u, currentMuzzle _u, currentMagazine _u] isEqualTo ((weaponState _u) select [0, 2]) + [(weaponState _u) select 3] }, true],
    // Vindicta (ActionUnitScareAway, ActionUnitShootAtTargetRange)
    ["assertEqual", { private _oh = call ws_fnc_unit; [weaponState _oh select 1, weaponState _oh select 2, weaponState _oh # 1] }, ["ws_rifle", "Single", "ws_rifle"]],
    // the ammo count follows the magazine
    ["assertEqual", { private _u = call ws_fnc_unit; _u setAmmo ["ws_rifle", 7]; (weaponState _u) select 4 }, 7],
    // the second muzzle: its own magazine, and "this" as fire mode is the muzzle
    ["assertEqual", { private _u = call ws_fnc_unit; _u selectWeapon "ws_gl"; weaponState _u }, ["ws_rifle", "ws_gl", "ws_gl", "ws_gl_round", 1, 0, 0]],
    // the fire mode chosen with selectWeapon, until the selection changes
    ["assertEqual", {
        private _u = call ws_fnc_unit;
        _u selectWeapon ["ws_rifle", "ws_rifle", "FullAuto"];
        private _auto = (weaponState _u) select 2;
        private _other = (_u weaponState "ws_pistol") select 2;
        _u selectWeapon "ws_rifle";
        [_auto, _other, (weaponState _u) select 2]
    }, ["FullAuto", "Single", "Single"]],
    ["assertEqual", { private _u = call ws_fnc_unit; _u selectWeapon "ws_pistol"; weaponState _u }, ["ws_pistol", "ws_pistol", "Single", "ws_mag", 30, 0, 0]],
    // no magazine: roundReloadPhase -1
    ["assertEqual", {
        private _g = createGroup west;
        "B_Soldier_F" createUnit [[0, 0, 0], _g];
        private _u = (units _g) select 0;
        _u addWeapon "ws_pistol";
        weaponState _u
    }, ["ws_pistol", "ws_pistol", "Single", "", 0, -1, 0]],
    ["assertEqual", { private _u = call ws_fnc_unit; _u removeWeapon "ws_rifle"; _u removeWeapon "ws_pistol"; weaponState _u }, ws_empty],
    // unit weaponState weaponOrMuzzle, and the array form for a unit
    ["assertEqual", {
        private _u = call ws_fnc_unit;
        [_u weaponState "ws_pistol", _u weaponState "ws_gl", _u weaponState "ws_missing", currentWeapon _u]
    }, [["ws_pistol", "ws_pistol", "Single", "ws_mag", 30, 0, 0], ["ws_rifle", "ws_gl", "ws_gl", "ws_gl_round", 1, 0, 0], ws_empty, "ws_rifle"]],
    ["assertEqual", { private _u = call ws_fnc_unit; [weaponState [_u, [], "ws_pistol"], weaponState [_u, [-1]]] }, [["ws_pistol", "ws_pistol", "Single", "ws_mag", 30, 0, 0], ["ws_rifle", "ws_rifle", "Single", "ws_mag", 30, 0, 0]]],
    // a vehicle: the selected (else first) turret weapon and its magazine on that turret
    ["assertEqual", { weaponState call ws_fnc_tank }, ["ws_cannon", "ws_cannon", "player", "ws_shell", 12, 0, 0]],
    ["assertEqual", { private _t = call ws_fnc_tank; _t selectWeapon "ws_hmg"; weaponState _t }, ["ws_hmg", "ws_hmg", "manual", "ws_belt", 100, 0, 0]],
    ["assertEqual", {
        private _t = call ws_fnc_tank;
        [weaponState [_t, [0, 0]], weaponState [_t, [0], "ws_cannon", "ws_cannon", "close"], weaponState [_t, [0], "ws_hmg"], weaponState [_t, [1]]]
    }, [["ws_hmg", "ws_hmg", "manual", "ws_belt", 100, 0, 0], ["ws_cannon", "ws_cannon", "close", "ws_shell", 12, 0, 0], ws_empty, ws_empty]],
    ["assertEqual", {
        private _t = "ws_tank" createVehicle [0, 0, 0];
        _t addWeaponTurret ["ws_cannon", [0]];
        weaponState _t
    }, ["ws_cannon", "ws_cannon", "player", "", 0, -1, 0]],
    ["assertEqual", { private _t = call ws_fnc_tank; _t weaponState "ws_hmg" }, ["ws_hmg", "ws_hmg", "manual", "ws_belt", 100, 0, 0]]
]
