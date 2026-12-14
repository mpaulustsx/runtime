// Mission/session queries, remoteExec context and stored-but-never-run handlers (ops_units.cpp).
[
    // ---- remote execution context
    ["assertFalse", ["isRemoteExecuted outside remoteExec", { isRemoteExecuted }]],
    ["assertEqual", ["remoteExecutedOwner outside remoteExec", { remoteExecutedOwner }], 0],
    ["assertEqual", ["isRemoteExecuted/remoteExecutedOwner inside remoteExecCall", {
        units_test_fnc_rx = { units_test_rx = [isRemoteExecuted, remoteExecutedOwner, isRemoteExecutedJIP, _this] };
        units_test_rx = [];
        [7] remoteExecCall ["units_test_fnc_rx", 0];
        units_test_rx
    }], [true, 2, false, [7]]],
    ["assertTrue",  ["the marker reaches functions called from remote-executed code", {
        units_test_fnc_inner = { isRemoteExecuted };
        units_test_fnc_outer = { units_test_rx = call units_test_fnc_inner };
        units_test_rx = false;
        remoteExec ["units_test_fnc_outer", 2];
        units_test_rx
    }]],
    ["assertFalse", ["isRemoteExecutedJIP", { isRemoteExecutedJIP }]],

    // ---- session facts
    ["assertFalse", ["isMultiplayerSolo", { isMultiplayerSolo }]],
    ["assertFalse", ["isGamePaused", { isGamePaused }]],
    ["assertEqual", ["briefingName", { briefingName }], "SQF-VM"],
    ["assertEqual", ["diag_fps is a fixed frame rate", { diag_fps }], 50],
    ["assertTrue",  ["diag_activeSQFScripts lists spawned scripts", {
        private _h = [] spawn { sleep 100 };
        private _r = diag_activeSQFScripts;
        terminate _h;
        (count _r > 0) && { _r findIf { !(_x isEqualTypeArray ["", "", true, 0]) } == -1 }
    }]],
    ["assertFalse", ["serverCommandAvailable", { serverCommandAvailable "#kick" }]],
    ["assertEqual", ["admin", { admin 2 }], 0],
    ["assertNil",   ["saveProfileNamespace", { saveProfileNamespace }]],
    ["assertEqual", ["getDLCs", { getDLCs 1 }], []],
    ["assertEqual", ["modParams of an unknown mod", { modParams ["expansion", ["name", "logo"]] }], []],
    ["assertEqual", ["configSourceModList", { configSourceModList (configFile >> "CfgPatches") }], []],
    ["assertEqual", ["configSourceAddonList", { configSourceAddonList (configFile >> "CfgPatches") }], []],
    ["assertNil",   ["saveGame", { saveGame }]],
    ["assertNil",   ["loadGame", { loadGame }]],

    // ---- time multiplier
    ["assertEqual", ["timeMultiplier defaults to 1", { timeMultiplier }], 1],
    ["assertEqual", ["setTimeMultiplier is read back", { setTimeMultiplier 4; private _r = timeMultiplier; setTimeMultiplier 1; _r }], 4],
    ["assertEqual", ["setTimeMultiplier is clamped to 0.1..120", { setTimeMultiplier 500; private _r = timeMultiplier; setTimeMultiplier 1; _r }], 120],

    // ---- stored handlers
    ["assertTrue",  ["onEachFrame is stored but never run", {
        units_test_frames = 0;
        onEachFrame { units_test_frames = units_test_frames + 1 };
        private _t = time; waitUntil { time > _t };
        onEachFrame {};
        units_test_frames == 0
    }]],
    ["assertNil",   ["onEachFrame string form", { onEachFrame "" }]],
    ["assertNil",   ["onPlayerConnected", { onPlayerConnected { diag_log _name } }]],
    ["assertNil",   ["onPlayerConnected string form", { onPlayerConnected "" }]]
]
