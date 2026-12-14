// Visibility/simulation, textures, mass, simple objects, ownership, score, fatigue,
// chat, curator, triggers and documented no-ops (ops_units.cpp).
[
    ["setup", {
        private _g = createGroup west;
        private _u = _g createUnit ["B_Soldier_F", [0,0,0], [], 0, "NONE"];
        private _v = "B_MRAP_01_F" createVehicle [10,10,0];
        [] call _this;
    }],

    // ---- visibility / simulation
    ["assertFalse", ["objects start visible", { isObjectHidden _v }]],
    ["assertTrue",  ["hideObject", { _v hideObject true; isObjectHidden _v }]],
    ["assertFalse", ["hideObjectGlobal false shows it again", { _v hideObjectGlobal true; _v hideObjectGlobal false; isObjectHidden _v }]],
    ["assertTrue",  ["simulation starts enabled", { simulationEnabled _v }]],
    ["assertFalse", ["enableSimulation", { _v enableSimulation false; simulationEnabled _v }]],
    ["assertFalse", ["enableSimulationGlobal", { _u enableSimulationGlobal false; simulationEnabled _u }]],
    ["assertFalse", ["dynamic simulation starts off", { dynamicSimulationEnabled _v }]],
    ["assertTrue",  ["enableDynamicSimulation object", { _v enableDynamicSimulation true; dynamicSimulationEnabled _v }]],
    ["assertTrue",  ["enableDynamicSimulation group", { _g enableDynamicSimulation true; dynamicSimulationEnabled _g }]],
    ["assertTrue",  ["the player triggers dynamic simulation", { canTriggerDynamicSimulation player }]],
    ["assertFalse", ["other units do not by default", { canTriggerDynamicSimulation _u }]],
    ["assertTrue",  ["triggerDynamicSimulation", { _u triggerDynamicSimulation true; canTriggerDynamicSimulation _u }]],
    ["assertEqual", ["dynamic simulation distance defaults", { ["Group", "Vehicle", "EmptyVehicle", "Prop"] apply { dynamicSimulationDistance _x } }], [500, 350, 250, 50]],
    ["assertEqual", ["setDynamicSimulationDistance", { "Group" setDynamicSimulationDistance 900; private _r = dynamicSimulationDistance "group"; "Group" setDynamicSimulationDistance 500; _r }], 900],
    ["assertFalse", ["the dynamic simulation system starts off", { dynamicSimulationSystemEnabled }]],
    ["assertTrue",  ["enableDynamicSimulationSystem", { enableDynamicSimulationSystem true; private _r = dynamicSimulationSystemEnabled; enableDynamicSimulationSystem false; _r }]],

    // ---- textures / mass / model
    ["assertEqual", ["an untouched object has no textures", { getObjectTextures _v }], []],
    ["assertEqual", ["setObjectTexture is read back", { _v setObjectTexture [1, "a.paa"]; getObjectTextures _v }], ["", "a.paa"]],
    ["assertEqual", ["setObjectTextureGlobal is read back", { _v setObjectTextureGlobal [0, "#(argb,8,8,3)color(1,0,0,1)"]; getObjectTextures _v }], ["#(argb,8,8,3)color(1,0,0,1)"]],
    ["assertEqual", ["getMass defaults", { [getMass _v, getMass _u] }], [1000, 80]],
    ["assertEqual", ["setMass", { _v setMass 2500; getMass _v }], 2500],
    ["assertEqual", ["setMass array form", { _v setMass [3000, 2]; getMass _v }], 3000],
    ["assertEqual", ["getMass objNull", { getMass objNull }], 0],
    ["assertEqual", ["getModelInfo of a vehicle", { getModelInfo _v }], ["", "", false, [0,0,0]]],
    ["assertEqual", ["getModelInfo of a unit", { (getModelInfo _u)#2 }], true],

    // ---- simple objects
    ["assertTrue",  ["createSimpleObject", {
        private _o = createSimpleObject ["\A3\Structures_F\Items\Food\Can_V3_F.p3d", [1,2,3]];
        isSimpleObject _o && { !simulationEnabled _o } && { getPos _o isEqualTo [1,2,3] }
    }]],
    ["assertFalse", ["regular objects are not simple", { isSimpleObject _v }]],
    ["assertEqual", ["a simple object has no seats", { fullCrew [createSimpleObject ["Land_Can_V3_F", [0,0,0], true], "", true] }], []],

    // ---- actions
    ["assertEqual", ["actionIDs lists added actions", { _v addAction ["a", {}]; _v addAction ["b", {}]; actionIDs _v }], [0, 1]],
    ["assertEqual", ["removeAllActions", { _v addAction ["a", {}]; _v addAction ["b", {}]; removeAllActions _v; actionIDs _v }], []],

    // ---- ownership
    ["assertEqual", ["owner defaults to the server", { owner _v }], 2],
    ["assertTrue",  ["setOwner is read back", { (_v setOwner 5) && { owner _v == 5 } }]],
    ["assertFalse", ["setOwner refuses ids below 2", { _v setOwner 0 }]],
    ["assertEqual", ["groupOwner defaults to the server", { groupOwner _g }], 2],
    ["assertTrue",  ["setGroupOwner moves the group and its units", { (_g setGroupOwner 4) && { groupOwner _g == 4 } && { owner _u == 4 } }]],
    ["assertTrue",  ["deleteGroupWhenEmpty is accepted with the boolean form", { _g deleteGroupWhenEmpty false; !isGroupDeletedWhenEmpty _g }]],

    // ---- score / rating / fatigue
    ["assertEqual", ["score and rating start at 0", { [score _u, rating _u] }], [0, 0]],
    ["assertEqual", ["addScore / addRating accumulate", { _u addScore 2; _u addScore 3; _u addRating 100; _u addRating -30; [score _u, rating _u] }], [5, 70]],
    ["assertEqual", ["setFatigue is read back", { _u setFatigue 0.4; getFatigue _u }], 0.4],
    ["assertEqual", ["enableFatigue false resets fatigue and ignores setFatigue", { _u setFatigue 0.4; _u enableFatigue false; _u setFatigue 0.9; getFatigue _u }], 0],

    // ---- chat (logged)
    ["assertNil",   ["groupChat", { _u groupChat "hello group" }]],
    ["assertNil",   ["sideChat", { _u sideChat "hello side" }]],
    ["assertNil",   ["sideChat [side, identity]", { [west, "HQ"] sideChat "hello side" }]],
    ["assertNil",   ["vehicleChat", { _v vehicleChat "hello vehicle" }]],
    ["assertNil",   ["globalChat", { _u globalChat "hello all" }]],
    ["assertNil",   ["commandChat", { _u commandChat "hello command" }]],

    // ---- stored settings and documented no-ops
    ["assertNil",   ["disableCollisionWith", { _u disableCollisionWith _v }]],
    ["assertNil",   ["enableCollisionWith", { _u enableCollisionWith _v }]],
    ["assertNil",   ["addForce", { _v addForce [[0,0,1000], [0,0,0]] }]],
    ["assertNil",   ["addTorque", { _v addTorque [0,0,1000] }]],
    ["assertNil",   ["enableWeaponDisassembly", { _v enableWeaponDisassembly false }]],
    ["assertNil",   ["setLightBrightness", { _v setLightBrightness 0.5 }]],
    ["assertNil",   ["setConvoySeparation", { _v setConvoySeparation 30 }]],
    ["assertTrue",  ["setAutonomous is read back", { _v setAutonomous true; isAutonomous _v }]],
    ["assertEqual", ["speaker defaults to empty", { speaker _u }], ""],
    ["assertEqual", ["setSpeaker is read back", { _u setSpeaker "Male01ENG"; speaker _u }], "Male01ENG"],
    ["assertEqual", ["synchronizedObjects", { synchronizedObjects _u }], []],

    // ---- curator / remains / resources
    ["assertTrue",  ["addCuratorEditableObjects is read back", {
        private _cur = "ModuleCurator_F" createVehicle [0,0,0];
        _cur addCuratorEditableObjects [[_u, _v], false];
        _cur removeCuratorEditableObjects [[_u], false];
        curatorEditableObjects _cur isEqualTo [_v]
    }]],
    ["assertEqual", ["curatorSelected", { curatorSelected }], [[], [], [], []]],
    ["assertEqual", ["allCurators", { allCurators }], []],
    ["assertNil",   ["addToRemainsCollector", { addToRemainsCollector [_u, _v] }]],
    ["assertNil",   ["addResources", { _u addResources ["res1"] }]],

    // ---- triggers: settings are stored, never evaluated
    ["setup", {
        private _t = createTrigger ["EmptyDetector", [5,5,0], false];
        [] call _this;
    }],
    ["assertTrue",  ["createTrigger places the trigger", { (!isNull _t) && { getPos _t isEqualTo [5,5,0] } }]],
    ["assertEqual", ["trigger defaults", { [triggerArea _t, triggerActivation _t, triggerStatements _t, triggerTimeout _t, triggerType _t, triggerText _t, triggerInterval _t] }],
        [[0, 0, 0, false, -1], ["NONE", "PRESENT", false], ["this", "", ""], [0, 0, 0, false], "NONE", "", 0.5]],
    ["assertEqual", ["setTriggerArea", { _t setTriggerArea [100, 50, 45, true, 20]; triggerArea _t }], [100, 50, 45, true, 20]],
    ["assertEqual", ["setTriggerArea without height", { _t setTriggerArea [10, 20, 0, false]; triggerArea _t }], [10, 20, 0, false, -1]],
    ["assertEqual", ["setTriggerActivation", { _t setTriggerActivation ["west", "present", true]; triggerActivation _t }], ["WEST", "PRESENT", true]],
    ["assertEqual", ["setTriggerStatements", { _t setTriggerStatements ["this", "hint 'on'", "hint 'off'"]; triggerStatements _t }], ["this", "hint 'on'", "hint 'off'"]],
    ["assertEqual", ["setTriggerTimeout", { _t setTriggerTimeout [1, 2, 3, true]; triggerTimeout _t }], [1, 2, 3, true]],
    ["assertEqual", ["setTriggerType", { _t setTriggerType "END1"; triggerType _t }], "END1"],
    ["assertEqual", ["setTriggerText", { _t setTriggerText "Alpha"; triggerText _t }], "Alpha"],
    ["assertEqual", ["setTriggerInterval", { _t setTriggerInterval 2; triggerInterval _t }], 2],
    ["assertFalse", ["triggers never activate", { _t setTriggerStatements ["true", "", ""]; triggerActivated _t }]],
    ["assertEqual", ["list is empty", { list _t }], []],
    ["assertTrue",  ["setSide on a trigger", { _t setSide east; side _t isEqualTo east }]],
    ["assertEqual", ["triggerArea of a non-trigger", { triggerArea (createGroup west createUnit ["B_Soldier_F", [0,0,0], [], 0, "NONE"]) }], []]
]
