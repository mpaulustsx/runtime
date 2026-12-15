// Side relations: getFriend/setFriend and the hostility targets derives from
// them (ops_units.cpp). The defaults are Arma's (BIKI Side Relations:
// independent friendly to west). The tests run in order and share the
// relations, so each one that changes them puts them back.
[
    ["setup", {
        private _g = createGroup west;
        private _u = _g createUnit ["B_Soldier_F", [0,0,0], [], 0, "NONE"];
        private _i = (createGroup independent) createUnit ["I_Soldier_F", [50,0,0], [], 0, "NONE"];
        private _e = (createGroup east) createUnit ["O_Soldier_F", [100,0,0], [], 0, "NONE"];
        [] call _this;
    }],

    // ---- defaults
    ["assertEqual", ["main sides are friendly to themselves", { [west getFriend west, east getFriend east, independent getFriend independent, civilian getFriend civilian] }], [1, 1, 1, 1]],
    ["assertEqual", ["west and east are enemies", { [west getFriend east, east getFriend west] }], [0, 0]],
    ["assertEqual", ["independent is friendly to west and hostile to east", {
        [independent getFriend west, west getFriend independent, independent getFriend east, east getFriend independent]
    }], [1, 1, 0, 0]],
    ["assertEqual", ["every main side is friendly to civilians", { [west getFriend civilian, east getFriend civilian, resistance getFriend civilian] }], [1, 1, 1]],
    ["assertEqual", ["civilians are friendly to west and independent, not to east", { [civilian getFriend west, civilian getFriend independent, civilian getFriend east] }], [1, 1, 0]],
    ["assertEqual", ["every side is friendly to sideFriendly and hostile to sideEnemy", {
        [west getFriend sideFriendly, sideEnemy getFriend sideFriendly, sideLogic getFriend sideFriendly, east getFriend sideEnemy, sideEnemy getFriend sideEnemy]
    }], [1, 1, 1, 0, 0]],
    ["assertEqual", ["logic is friendly to the main sides", { [sideLogic getFriend west, sideLogic getFriend east, sideLogic getFriend independent, sideLogic getFriend civilian] }], [1, 1, 1, 1]],
    ["assertEqual", ["blufor/opfor are the same sides", { [blufor getFriend opfor, opfor getFriend blufor] }], [0, 0]],

    // ---- setFriend
    ["assertEqual", ["setFriend sets one direction only", {
        east setFriend [independent, 0.9];
        private _r = [east getFriend independent, independent getFriend east];
        east setFriend [independent, 0];
        _r
    }], [0.9, 0]],
    ["assertEqual", ["setFriend both ways (as CivilWarGameMode does)", {
        east setFriend [independent, 1];
        independent setFriend [east, 1];
        private _r = [east getFriend independent, independent getFriend east];
        east setFriend [independent, 0];
        independent setFriend [east, 0];
        _r
    }], [1, 1]],
    ["assertEqual", ["setFriend values are clamped to 0..1", {
        west setFriend [east, 5];
        private _hi = west getFriend east;
        west setFriend [east, -3];
        [_hi, west getFriend east]
    }], [1, 0]],
    ["assertEqual", ["a side can be made hostile to itself", { west setFriend [west, 0]; private _r = west getFriend west; west setFriend [west, 1]; _r }], 0],
    ["assertNil", ["setFriend returns nothing", { west setFriend [civilian, 1] }]],

    // ---- targets [true] follows the relations
    ["assertTrue", ["targets enemyOnly uses the default relations", {
        _u reveal _i; _u reveal _e;
        (_u targets [true]) isEqualTo [_e]
    }]],
    ["assertTrue", ["targets enemyOnly follows setFriend", {
        _u reveal _i; _u reveal _e;
        west setFriend [independent, 0.5];
        west setFriend [east, 0.6];
        private _r = _u targets [true];
        west setFriend [independent, 1];
        west setFriend [east, 0];
        _r isEqualTo [_i]
    }]],
    ["assertTrue", ["hostility is judged from the observer's side", {
        _i reveal _u; _e reveal _u;
        independent setFriend [west, 0];
        east setFriend [west, 1];
        private _r = [_i targets [true], _e targets [true]];
        independent setFriend [west, 1];
        east setFriend [west, 0];
        _r isEqualTo [[_u], []]
    }]]
]
