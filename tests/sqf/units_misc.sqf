// Action texts, turret paths, faces, destinations and dynamic simulation
// multipliers (ops_units.cpp). Without the classname check the test vehicles
// have no config, so they use the default seat layout: driver, gunner [0],
// commander [0,0] and cargo seats.
[
    ["setup", {
        private _g = createGroup west;
        private _u = _g createUnit ["B_Soldier_F", [0,0,0], [], 0, "NONE"];
        private _v = "B_MRAP_01_F" createVehicle [10,10,0];
        [] call _this;
    }],

    // ---- addAction / actionParams / setUserActionText
    ["assertEqual", ["actionParams of a minimal action uses addAction's defaults", {
        private _id = _u addAction ["Hello", ""];
        private _p = _u actionParams _id;
        [count _p, isNil { _p # 2 }, _p select [0, 2], _p select [3, 11]]
    }], [14, true, ["Hello", ""], [1.5, true, true, "", "true", 50, false, "", "", "", ""]]],
    ["assertEqual", ["actionParams returns the given arguments", {
        private _id = _v addAction ["Load", "", [1, 2], 6, false, false, "", "alive _target", 5, true, "sel", "mem"];
        _v actionParams _id
    }], ["Load", "", [1, 2], 6, false, false, "", "alive _target", 5, true, "", "", "sel", "mem"]],
    ["assertEqual", ["actionParams gives code scripts as text", {
        private _id = _u addAction ["Run", { hint "x" }];
        (_u actionParams _id) select 1
    }], "hint ""x"""],
    ["assertEqual", ["setUserActionText changes the title (BIKI example 1)", {
        private _id = _u addAction ["Hello", ""];
        _u setUserActionText [_id, "Good Bye"];
        (_u actionParams _id) select 0
    }], "Good Bye"],
    ["assertEqual", ["setUserActionText sets the window texts", {
        private _id = _v addAction ["Some Action", {}];
        _v setUserActionText [_id, "Some Action", "<t color='#ff0000'>Background</t>", "<t color='#00ff00'>Foreground</t>"];
        (_v actionParams _id) select [10, 2]
    }], ["<t color='#ff0000'>Background</t>", "<t color='#00ff00'>Foreground</t>"]],
    ["assertEqual", ["setUserActionText in the JNL form keeps the other parameters", {
        private _id = _v addAction ["Get in", { true }, nil, 0, true, false, "", "vehicle player == player", 5, false, ""];
        _v setUserActionText [_id, "Get in Gunner", "<t size='2'><img image='getingunner_ca.paa'/></t>"];
        private _p = _v actionParams _id;
        [_p # 0, _p # 3, _p # 5, _p # 7, _p # 8, _p # 10, _p # 11]
    }], ["Get in Gunner", 0, false, "vehicle player == player", 5, "<t size='2'><img image='getingunner_ca.paa'/></t>", ""]],
    ["assertEqual", ["setUserActionText accepts structured text", {
        private _id = _u addAction ["A", ""];
        _u setUserActionText [_id, parseText "<t>B</t>"];
        typeName ((_u actionParams _id) select 0)
    }], "TEXT"],
    ["assertEqual", ["setUserActionText does not change the array given to addAction", {
        private _args = ["Original", ""];
        private _id = _u addAction _args;
        _u setUserActionText [_id, "Changed"];
        [_args select 0, (_u actionParams _id) select 0]
    }], ["Original", "Changed"]],
    ["assertEqual", ["setUserActionText on an unknown id or objNull changes nothing", {
        private _id = _u addAction ["Kept", ""];
        _u setUserActionText [_id + 100, "Nope"];
        objNull setUserActionText [_id, "Nope"];
        [(_u actionParams _id) select 0, actionIDs _u]
    }], ["Kept", [0]]],
    ["assertEqual", ["actionParams of a removed action and of objNull", {
        private _id = _u addAction ["Gone", ""];
        _u removeAction _id;
        [_u actionParams _id, objNull actionParams 0] apply { [_x # 0, _x # 3, _x # 8] }
    }], [["", 1.5, 50], ["", 1.5, 50]]],

    // ---- allTurrets
    ["assertEqual", ["allTurrets of the default layout", { allTurrets _v }], [[0], [0, 0]]],
    ["assertEqual", ["allTurrets with FFV turrets", { allTurrets [_v, true] }], [[0], [0, 0]]],
    ["assertEqual", ["allTurrets without FFV turrets", { allTurrets [_v, false] }], [[0], [0, 0]]],
    ["assertEqual", ["allTurrets matches the fullCrew turret paths", {
        private _paths = (fullCrew [_v, "", true]) select { _x # 3 isNotEqualTo [] } apply { _x # 3 };
        _paths isEqualTo allTurrets _v
    }], true],
    ["assertEqual", ["JNG garage: driver plus all turrets", { [[-1]] + (allturrets [_v, true]) }], [[-1], [0], [0, 0]]],
    ["assertEqual", ["allTurrets of a man and of objNull", { [allTurrets _u, allTurrets objNull, allTurrets [objNull, true]] }], [[], [], []]],

    // ---- face / setFace
    ["assertEqual", ["a man has the default face", { face _u }], "WhiteHead_01"],
    ["assertEqual", ["setFace is read back by face", { _u setFace "AfricanHead_02"; face _u }], "AfricanHead_02"],
    ["assertEqual", ["a vehicle and objNull have no face", { _v setFace "WhiteHead_05"; [face _v, face objNull] }], ["", ""]],
    ["assertEqual", ["JNA arsenal: face as getVariable default", { _u getVariable ["BIS_fnc_arsenal_face", face _u] }], "WhiteHead_01"],

    // ---- setDestination / expectedDestination
    ["assertEqual", ["expectedDestination before setDestination", { _u setPos [5, 6, 0]; expectedDestination _u }], [[5, 6, 0], "DoNotPlan", false]],
    ["assertEqual", ["setDestination is read back by expectedDestination", {
        _u setDestination [[100, 200, 0], "FORMATION PLANNED", true];
        expectedDestination _u
    }], [[100, 200, 0], "FORMATION PLANNED", true]],
    ["assertEqual", ["setDestination with a 2D position", {
        _u setDestination [[7, 8], "LEADER PLANNED", false];
        expectedDestination _u
    }], [[7, 8, 0], "LEADER PLANNED", false]],
    ["assertEqual", ["setDestination does not move the unit", {
        _u setPos [1, 2, 0];
        _u setDestination [getPos _u vectorAdd [50, 0, 0], "LEADER DIRECT", true];
        getPos _u
    }], [1, 2, 0]],
    ["assertEqual", ["expectedDestination of objNull", { expectedDestination objNull }], [[0, 0, 0], "DoNotPlan", false]],

    // ---- dynamic simulation distance multipliers
    ["assertEqual", ["IsMoving defaults to 2", { dynamicSimulationDistanceCoef "IsMoving" }], 2],
    ["assertEqual", ["setDynamicSimulationDistanceCoef is read back (case-insensitive)", {
        "IsMoving" setDynamicSimulationDistanceCoef 3;
        private _r = dynamicSimulationDistanceCoef "ismoving";
        "IsMoving" setDynamicSimulationDistanceCoef 2;
        _r
    }], 3],
    ["assertEqual", ["other classes are stored too and default to 1", {
        private _before = dynamicSimulationDistanceCoef "Group";
        "Group" setDynamicSimulationDistanceCoef 2;
        [_before, dynamicSimulationDistanceCoef "Group"]
    }], [1, 2]]
]
