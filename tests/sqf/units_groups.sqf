// Groups, membership, leaders, identity and side (ops_units.cpp).
// Objects persist across cases of a file, so every case gets fresh ones from setup.
[
    ["setup", {
        private _g = createGroup west;
        private _u = _g createUnit ["B_Soldier_F", [0,0,0], [], 0, "NONE"];
        private _u2 = _g createUnit ["B_Soldier_F", [5,0], [], 0, "NONE"];
        private _v = "C_Offroad_01_F" createVehicle [10,10,0];
        [] call _this;
    }],

    // ---- group / leader / createUnit membership
    ["assertTrue",  ["group createUnit puts the unit in the group", { group _u isEqualTo _g }]],
    ["assertEqual", ["createUnit accepts a 2D position", { getPos _u2 select [0,2] }], [5,0]],
    ["assertTrue",  ["createUnit, createVehicle and createAgent place within the placement radius", {
        private _g2 = createGroup west;
        private _objects = [];
        for "_i" from 1 to 40 do {
            _objects pushBack (_g2 createUnit ["B_Soldier_F", [100, 100, 0], [], 10, "NONE"]);
            _objects pushBack createVehicle ["B_MRAP_01_F", [100, 100, 0], [], 10, "NONE"];
            _objects pushBack createAgent ["C_man_1", [100, 100, 0], [], 10, "NONE"];
        };
        private _distances = _objects apply { _x distance2D [100, 100, 0] };
        private _ok = (_distances findIf { _x > 10.001 }) == -1 && { (_distances findIf { _x > 0.001 }) != -1 };
        { deleteVehicle _x } forEach _objects;
        _ok
    }]],
    ["assertTrue",  ["a placement radius below 0.5 still places the unit", {
        private _o = (createGroup west) createUnit ["B_Soldier_F", [100, 100, 0], [], 0.3, "NONE"];
        private _ok = !isNull _o && { _o distance2D [100, 100, 0] <= 0.301 };
        deleteVehicle _o;
        _ok
    }]],
    ["assertTrue",  ["units lists the members in join order", { units _g isEqualTo [_u, _u2] }]],
    ["assertTrue",  ["the first member becomes leader", { leader _g isEqualTo _u }]],
    ["assertTrue",  ["leader of a unit is its group's leader", { leader _u2 isEqualTo _u }]],
    ["assertTrue",  ["string createUnit form joins the group too", {
        private _u3 = "B_Soldier_F" createUnit [[1,1,0], _g, "", 0.7, "CORPORAL"];
        (group _u3 isEqualTo _g) && { skill _u3 == 0.7 } && { rank _u3 == "CORPORAL" }
    }]],
    ["assertTrue",  ["group objNull is grpNull", { isNull group objNull }]],
    ["assertTrue",  ["leader objNull is objNull", { isNull leader objNull }]],
    ["assertTrue",  ["leader of an empty group is objNull", { isNull leader createGroup east }]],
    ["assertTrue",  ["an empty vehicle has no group", { isNull group _v }]],
    ["assertTrue",  ["a crewed vehicle's group is its commander's", { _u moveInDriver _v; group _v isEqualTo _g }]],

    // ---- setLeader / selectLeader
    ["assertTrue",  ["setLeader makes a member leader", { _g setLeader _u2; leader _g isEqualTo _u2 }]],
    ["assertTrue",  ["setLeader with a non-member is refused", {
        private _o = (createGroup east) createUnit ["O_Soldier_F", [0,0,0], [], 0, "NONE"];
        _g setLeader _o; leader _g isEqualTo _u
    }]],

    // ---- join / joinSilent
    ["assertTrue",  ["join moves units into the target group", {
        private _g2 = createGroup west;
        [_u2] join _g2;
        (group _u2 isEqualTo _g2) && { units _g isEqualTo [_u] } && { leader _g2 isEqualTo _u2 }
    }]],
    ["assertTrue",  ["joinSilent with a unit target joins that unit's group", {
        private _g2 = createGroup west;
        private _o = _g2 createUnit ["B_Soldier_F", [0,0,0], [], 0, "NONE"];
        _u2 joinSilent _o;
        group _u2 isEqualTo _g2
    }]],
    ["assertTrue",  ["joinSilent grpNull gives the unit a new group of its side", {
        [_u2] joinSilent grpNull;
        !(group _u2 isEqualTo _g) && { !isNull group _u2 } && { side group _u2 isEqualTo west } && { units _g isEqualTo [_u] }
    }]],
    ["assertTrue",  ["leaving re-elects the leader", { [_u] joinSilent grpNull; leader _g isEqualTo _u2 }]],
    ["assertTrue",  ["a group created with deleteWhenEmpty is deleted when its last unit leaves", {
        private _g2 = createGroup [west, true];
        private _o = _g2 createUnit ["B_Soldier_F", [0,0,0], [], 0, "NONE"];
        [_o] joinSilent _g;
        isNull _g2
    }]],
    ["assertTrue",  ["deleteGroupWhenEmpty is read back", {
        _g deleteGroupWhenEmpty true; isGroupDeletedWhenEmpty _g
    }]],
    ["assertFalse", ["groups are not deleted when empty by default", { isGroupDeletedWhenEmpty createGroup west }]],

    // ---- deleting units and groups
    ["assertTrue",  ["deleteGroup destroys an empty group", {
        private _g2 = createGroup west;
        private _r = deleteGroup _g2;
        isNil "_r" && { isNull _g2 } && { !(_g2 in allGroups) } && { !(_g2 in groups west) }
    }]],
    ["assertTrue",  ["deleteGroup keeps a group that still has units", {
        private _g2 = createGroup west;
        private _o = _g2 createUnit ["B_Soldier_F", [0,0,0], [], 0, "NONE"];
        deleteGroup _g2;
        !isNull _g2 && { _g2 in allGroups } && { group _o isEqualTo _g2 }
    }]],
    ["assertTrue",  ["deleting units then their group empties allGroups of it", {
        private _before = count allGroups;
        private _g2 = createGroup east;
        private _o = _g2 createUnit ["O_Soldier_F", [0,0,0], [], 0, "NONE"];
        deleteVehicle _o;
        deleteGroup _g2;
        count allGroups == _before
    }]],
    ["assertTrue",  ["a deleted leader passes the lead on", { deleteVehicle _u; (leader _g isEqualTo _u2) && { units _g isEqualTo [_u2] } }]],
    ["assertTrue",  ["deleting the last unit of a deleteGroupWhenEmpty group deletes it", {
        private _g2 = createGroup west;
        _g2 deleteGroupWhenEmpty true;
        private _o = _g2 createUnit ["B_Soldier_F", [0,0,0], [], 0, "NONE"];
        deleteVehicle _o;
        isNull _g2
    }]],
    ["assertTrue",  ["deleting the last unit of a plain group keeps the group", {
        private _g2 = createGroup west;
        private _o = _g2 createUnit ["B_Soldier_F", [0,0,0], [], 0, "NONE"];
        deleteVehicle _o;
        !isNull _g2 && { units _g2 isEqualTo [] } && { isNull leader _g2 }
    }]],
    ["assertTrue",  ["createGroup [side] creates a group of that side", { side createGroup [east] isEqualTo east }]],

    // ---- local / name
    ["assertTrue",  ["everything is local in a single process", { local _u && local _g && local _v }]],
    ["assertFalse", ["local objNull", { local objNull }]],
    ["assertFalse", ["local grpNull", { local grpNull }]],
    ["assertEqual", ["setName is read back by name", { _u setName "John Doe"; name _u }], "John Doe"],
    ["assertEqual", ["setName array form uses the full name", { _u setName ["Jane Roe", "Jane", "Roe"]; name _u }], "Jane Roe"],
    ["assertTrue",  ["units without setName get a deterministic name", { name _u2 isEqualType "" && { name _u2 != "" } && { name _u2 == name _u2 } }]],
    ["assertEqual", ["name objNull", { name objNull }], "Error: No vehicle"],
    ["assertEqual", ["name of an empty vehicle", { name _v }], "Error: No unit"],
    ["assertEqual", ["name of a crewed vehicle is its commander's", { _u setName "Driver"; _u moveInDriver _v; name _v }], "Driver"],

    // ---- side
    ["assertTrue",  ["side of a unit is its group's side", { side _u isEqualTo west }]],
    ["assertTrue",  ["side objNull is civilian", { side objNull isEqualTo civilian }]],
    ["assertTrue",  ["an empty vehicle is civilian", { side _v isEqualTo civilian }]],
    ["assertTrue",  ["a crewed vehicle takes its crew's side", { _u moveInCargo _v; side _v isEqualTo west }]],
    ["assertTrue",  ["captives are civilian", { _u setCaptive true; side _u isEqualTo civilian }]],
    ["assertTrue",  ["captive units keep their group's side", { _u setCaptive true; side group _u isEqualTo west }]],
    ["assertTrue",  ["dead units are civilian", { _u setDamage 1; side _u isEqualTo civilian }]],

    // ---- world lists
    ["assertTrue",  ["allGroups lists created groups", { _g in allGroups }]],
    ["assertTrue",  ["groups side lists the side's groups only", { (_g in groups west) && { !(_g in groups east) } }]],
    ["assertTrue",  ["units side lists living units of the side", {
        (_u in units west) && { !(_u in units east) } && { _u setDamage 1; !(_u in units west) }
    }]],
    ["assertTrue",  ["allUnits drops dead units", { (_u in allUnits) && { _u setDamage 1; !(_u in allUnits) } }]],
    ["assertFalse", ["allUnits holds no vehicles", { _v in allUnits }]],
    ["assertTrue",  ["allDead and allDeadMen", {
        _u setDamage 1; _v setDamage 1;
        (_u in allDead) && { _v in allDead } && { _u in allDeadMen } && { !(_v in allDeadMen) } && { !(_u2 in allDead) }
    }]],
    ["assertTrue",  ["agents are listed by agents, not allUnits", {
        private _a = createAgent ["C_man_1", [0,0,0], [], 0, "NONE"];
        (_a in agents) && { !(_a in allUnits) } && { isAgent _a } && { agent _a isEqualTo _a } && { !isAgent _u }
    }]],

    // ---- player
    ["assertTrue",  ["allPlayers holds the player", { allPlayers isEqualTo [player] }]],
    ["assertTrue",  ["playableUnits holds the player", { playableUnits isEqualTo [player] }]],
    ["assertTrue",  ["switchableUnits holds the player", { switchableUnits isEqualTo [player] }]],
    ["assertTrue",  ["playerSide follows the player's group", {
        private _p = player; [_p] joinSilent (createGroup east); playerSide isEqualTo east
    }]],
    ["assertTrue",  ["selectPlayer switches the player object", {
        private _old = player; selectPlayer _u; private _r = player isEqualTo _u && isPlayer _u; selectPlayer _old; _r
    }]],
    ["assertTrue",  ["cursorObject is objNull headless", { isNull cursorObject }]],
    ["assertTrue",  ["cursorTarget is objNull headless", { isNull cursorTarget }]],
    ["assertEqual", ["profileName", { profileName }], "SQF-VM"],
    ["assertEqual", ["profileNameSteam", { profileNameSteam }], "SQF-VM"]
]
