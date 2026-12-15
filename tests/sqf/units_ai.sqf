// AI state, skills, stances, animations, knowledge and accepted-but-ignored orders (ops_units.cpp).
[
    ["setup", {
        private _g = createGroup west;
        private _u = _g createUnit ["B_Soldier_F", [0,0,0], [], 0, "NONE"];
        private _u2 = _g createUnit ["B_Soldier_F", [5,0,0], [], 0, "NONE"];
        private _eg = createGroup east;
        private _e = _eg createUnit ["O_Soldier_F", [100,0,0], [], 0, "NONE"];
        private _v = "C_Offroad_01_F" createVehicle [10,10,0];
        [] call _this;
    }],

    // ---- behaviour / combat mode / formation / speed mode
    ["assertEqual", ["behaviour defaults to AWARE", { behaviour _u }], "AWARE"],
    ["assertEqual", ["group setBehaviour reaches its units", { _g setBehaviour "combat"; behaviour _u2 }], "COMBAT"],
    ["assertEqual", ["unit setBehaviour sets every unit of its group", { _u2 setBehaviour "STEALTH"; [behaviour _u, behaviour _u2, behaviour leader _g] }], ["STEALTH", "STEALTH", "STEALTH"]],
    ["assertEqual", ["unit setBehaviour leaves other groups alone", { _u setBehaviour "COMBAT"; behaviour _e }], "AWARE"],
    ["assertEqual", ["setBehaviour on a crewed vehicle sets its crew's group", { _u moveInDriver _v; _v setBehaviour "SAFE"; [behaviour _u, behaviour _u2] }], ["SAFE", "SAFE"]],
    ["assertEqual", ["a unit that left the group no longer shares it", { [_u] join grpNull; _u setBehaviour "STEALTH"; [behaviour _u, behaviour _u2] }], ["STEALTH", "AWARE"]],
    ["assertEqual", ["a groupless unit changes alone", {
        private _a = createAgent ["C_man_1", [0,0,0], [], 0, "NONE"];
        _a setBehaviour "STEALTH";
        private _r = [isNull group _a, behaviour _a, behaviour _u];
        deleteVehicle _a;
        _r
    }], [true, "STEALTH", "AWARE"]],
    ["assertEqual", ["group setBehaviour resets unit overrides", { _u setBehaviour "STEALTH"; _g setBehaviour "SAFE"; behaviour _u }], "SAFE"],
    ["assertEqual", ["an unknown behaviour is ignored", { _g setBehaviour "SLEEPY"; behaviour _u }], "AWARE"],
    ["assertEqual", ["behaviour objNull", { behaviour objNull }], "ERROR"],
    ["assertEqual", ["combatMode defaults to YELLOW", { combatMode _g }], "YELLOW"],
    ["assertEqual", ["setCombatMode on a unit sets its group's", { _u setCombatMode "red"; [combatMode _g, combatMode _u2] }], ["RED", "RED"]],
    ["assertEqual", ["formation defaults to WEDGE", { formation _u }], "WEDGE"],
    ["assertEqual", ["setFormation is read back", { _g setFormation "COLUMN"; formation _u }], "COLUMN"],
    ["assertEqual", ["speedMode defaults to NORMAL", { speedMode _g }], "NORMAL"],
    ["assertEqual", ["setSpeedMode is read back", { _u setSpeedMode "LIMITED"; speedMode _g }], "LIMITED"],
    ["assertNil",   ["setFormDir is accepted", { _g setFormDir 90 }]],
    ["assertNil",   ["setFormDir unit form is accepted", { _u setFormDir 90 }]],
    ["assertNil",   ["enableGunLights group form is accepted", { _g enableGunLights "forceOn" }]],
    ["assertNil",   ["enableGunLights unit form is accepted", { _u enableGunLights "auto" }]],
    ["assertNil",   ["enableGunLights legacy Boolean form is accepted", { _g enableGunLights false }]],

    // ---- skill
    ["assertEqual", ["skill defaults to 0.5", { skill _u }], 0.5],
    ["assertEqual", ["setSkill sets the general skill and the sub-skills follow", { _u setSkill 0.8; [skill _u, _u skill "aimingAccuracy"] }], [0.8, 0.8]],
    ["assertEqual", ["setSkill array sets one sub-skill", { _u setSkill ["aimingAccuracy", 0.3]; [_u skill "aimingAccuracy", _u skill "spotDistance", skill _u] }], [0.3, 0.5, 0.5]],
    ["assertEqual", ["sub-skill names are case-insensitive", { _u setSkill ["AIMINGSHAKE", 0.2]; _u skill "aimingShake" }], 0.2],
    ["assertEqual", ["setSkill is clamped to 0..1", { _u setSkill 3; skill _u }], 1],
    ["assertEqual", ["setSkill to a number resets the sub-skills", { _u setSkill ["courage", 0.1]; _u setSkill 0.6; _u skill "courage" }], 0.6],
    ["assertEqual", ["skill objNull", { skill objNull }], 0],

    // ---- AI features
    ["assertTrue",  ["AI features start enabled", { _u checkAIFeature "PATH" }]],
    ["assertFalse", ["disableAI is read back by checkAIFeature", { _u disableAI "path"; _u checkAIFeature "PATH" }]],
    ["assertTrue",  ["enableAI re-enables a feature", { _u disableAI "MOVE"; _u enableAI "move"; _u checkAIFeature "MOVE" }]],
    ["assertEqual", ["disableAI ALL disables every feature", { _u disableAI "ALL"; [_u checkAIFeature "TARGET", _u checkAIFeature "FSM", _u2 checkAIFeature "FSM"] }], [false, false, true]],
    ["assertTrue",  ["enableAI ALL enables every feature", { _u disableAI "ALL"; _u enableAI "ALL"; _u checkAIFeature "AUTOCOMBAT" }]],
    ["assertTrue",  ["global checkAIFeature", { checkAIFeature "AwareFormationSoft" }]],

    // ---- stance, speed, movement flags
    ["assertEqual", ["unitPos defaults to Auto", { unitPos _u }], "Auto"],
    ["assertEqual", ["setUnitPos is read back", { _u setUnitPos "DOWN"; unitPos _u }], "Down"],
    ["assertEqual", ["setUnitPosWeak is read back", { _u setUnitPosWeak "MIDDLE"; unitPos _u }], "Middle"],
    ["assertEqual", ["stance follows unitPos", { _u setUnitPos "DOWN"; private _a = stance _u; _u setUnitPos "MIDDLE"; [_a, stance _u] }], ["PRONE", "CROUCH"]],
    ["assertEqual", ["stance defaults to STAND", { stance _u }], "STAND"],
    ["assertEqual", ["stance in a vehicle", { _u moveInCargo _v; stance _u }], "UNDEFINED"],
    ["assertEqual", ["stance objNull", { stance objNull }], ""],
    ["assertNil",   ["forceSpeed is accepted", { _u forceSpeed 2 }]],
    ["assertNil",   ["limitSpeed is accepted", { _u limitSpeed 10 }]],
    ["assertTrue",  ["getSpeed gets faster from SLOW to FAST", {
        private _s = ["SLOW", "NORMAL", "FAST"] apply { _u getSpeed _x };
        (_s#0 < _s#1) && { _s#1 < _s#2 } && { (_v getSpeed "FAST") > (_s#2) }
    }]],
    ["assertTrue",  ["forceWalk is read back", { _u forceWalk true; isForcedWalk _u }]],
    ["assertFalse", ["isForcedWalk defaults to false", { isForcedWalk _u }]],
    ["assertFalse", ["nobody flees: there is no morale", { _u allowFleeing 1; _g allowFleeing 1; fleeing _u }]],
    ["assertTrue",  ["stop is read back by stopped", { _u stop true; stopped _u }]],
    ["assertFalse", ["stop false", { _u stop true; _u stop false; stopped _u }]],

    // ---- captive / damage / rank / life state
    ["assertEqual", ["setCaptive number form", { _u setCaptive 5; [captive _u, captiveNum _u] }], [true, 5]],
    ["assertEqual", ["setCaptive 0 releases", { _u setCaptive 5; _u setCaptive 0; [captive _u, captiveNum _u] }], [false, 0]],
    ["assertEqual", ["boolean setCaptive is read back as number", { _u setCaptive true; captiveNum _u }], 1],
    ["assertTrue",  ["isDamageAllowed defaults to true", { isDamageAllowed _u }]],
    ["assertFalse", ["allowDamage is read back by isDamageAllowed", { _u allowDamage false; isDamageAllowed _u }]],
    ["assertEqual", ["rank defaults to PRIVATE", { rank _u }], "PRIVATE"],
    ["assertEqual", ["setUnitRank is read back", { _u setUnitRank "sergeant"; [rank _u, rankId _u] }], ["SERGEANT", 2]],
    ["assertEqual", ["an unknown rank is ignored", { _u setUnitRank "ADMIRAL"; rank _u }], "PRIVATE"],
    ["assertEqual", ["lifeState HEALTHY", { lifeState _u }], "HEALTHY"],
    ["assertEqual", ["lifeState INJURED", { _u setDamage 0.5; lifeState _u }], "INJURED"],
    ["assertEqual", ["lifeState INCAPACITATED", { _u setUnconscious true; [lifeState _u, incapacitatedState _u] }], ["INCAPACITATED", "UNCONSCIOUS"]],
    ["assertEqual", ["lifeState DEAD", { _u setDamage 1; lifeState _u }], "DEAD"],
    ["assertEqual", ["incapacitatedState of a conscious unit", { incapacitatedState _u }], ""],

    // ---- animations
    ["assertEqual", ["animationState default", { animationState _u }], "amovpercmstpsnonwnondnon"],
    ["assertEqual", ["switchMove is read back in lower case", { _u switchMove "AmovPpneMstpSrasWrflDnon"; animationState _u }], "amovppnemstpsraswrfldnon"],
    ["assertEqual", ["switchMove array form", { _u switchMove ["AmovPknlMstpSrasWrflDnon", 0, 0, false]; animationState _u }], "amovpknlmstpsraswrfldnon"],
    ["assertEqual", ["playMove reaches its move at once", { _u playMove "AmovPercMwlkSrasWrflDf"; animationState _u }], "amovpercmwlksraswrfldf"],
    ["assertEqual", ["playMoveNow reaches its move at once", { _u playMoveNow "Acts_Briefing_Intro"; animationState _u }], "acts_briefing_intro"],
    ["assertNil",   ["playAction is accepted", { _u playAction "Salute" }]],
    ["assertNil",   ["playActionNow is accepted", { _u playActionNow "Salute" }]],
    ["assertNil",   ["switchAction is accepted", { _u switchAction "Salute" }]],

    // ---- knowledge
    ["assertEqual", ["knowsAbout starts at 0", { _u knowsAbout _e }], 0],
    ["assertEqual", ["reveal object reveals with 1.5", { _u reveal _e; _u knowsAbout _e }], 1.5],
    ["assertEqual", ["reveal reaches the whole group", { _u reveal [_e, 3]; [_g knowsAbout _e, _u2 knowsAbout _e] }], [3, 3]],
    ["assertEqual", ["reveal is clamped to 4", { _g reveal [_e, 9]; _u knowsAbout _e }], 4],
    ["assertEqual", ["reveal never lowers knowledge", { _g reveal [_e, 3]; _g reveal [_e, 1]; _g knowsAbout _e }], 3],
    ["assertEqual", ["knowsAbout side form", { _g reveal [_e, 2]; [west knowsAbout _e, east knowsAbout _e] }], [2, 0]],
    ["assertEqual", ["forgetTarget", { _g reveal [_e, 2]; _u forgetTarget _e; _g knowsAbout _e }], 0],
    ["assertEqual", ["forgetTarget group form", { _g reveal [_e, 2]; _g forgetTarget _e; _u2 knowsAbout _e }], 0],
    ["assertEqual", ["targetKnowledge of an unknown target", { _u targetKnowledge _e }], [false, false, 0, 0, sideUnknown, 0, [0,0,0]]],
    ["assertTrue",  ["targetKnowledge of a revealed target", {
        _u reveal [_e, 2];
        (_u targetKnowledge _e) params ["_byGroup", "_byUnit", "_lastSeen", "_lastThreat", "_side", "_err", "_pos"];
        _byGroup && _byUnit && { _side isEqualTo east } && { _pos isEqualTo getPos _e } && { _lastSeen >= 0 }
    }]],
    ["assertTrue",  ["targets lists revealed targets", { _u reveal _e; _u reveal _u2; (_e in (_u targets [])) && { _u2 in (_u targets []) } }]],
    ["assertTrue",  ["targets enemyOnly drops friends", { _u reveal _e; _u reveal _u2; (_u targets [true]) isEqualTo [_e] }]],
    ["assertEqual", ["targets distance filter", { _u reveal _e; _u targets [false, 50] }], []],
    ["assertTrue",  ["targetsQuery lists revealed targets", {
        _u reveal [_e, 2];
        private _q = _u targetsQuery [objNull, sideUnknown, "", [], 0];
        (count _q == 1) && { (_q#0#1) isEqualTo _e } && { (_q#0#0) == 0.5 } && { (_q#0#2) isEqualTo east }
    }]],
    ["assertTrue",  ["targetsQuery side filter", { _u reveal [_e, 2]; (_u targetsQuery [objNull, west, "", [], 0]) isEqualTo [] }]],

    // ---- orders: accepted and ignored, or carried out at once
    ["assertNil",   ["doStop", { doStop _u }]],
    ["assertNil",   ["doStop array", { doStop [_u, _u2] }]],
    ["assertNil",   ["doFollow", { _u2 doFollow _u }]],
    ["assertNil",   ["doWatch", { _u doWatch [1,2,3] }]],
    ["assertNil",   ["lookAt", { _u lookAt _e }]],
    ["assertNil",   ["glanceAt", { [_u] glanceAt _e }]],
    ["assertNil",   ["doTarget", { _u doTarget _e }]],
    ["assertNil",   ["doFire", { _u doFire _e }]],
    ["assertNil",   ["action", { _u action ["Salute", _u] }]],
    ["assertNil",   ["forceWeaponFire", { _u forceWeaponFire ["arifle_MX_F", "Single"] }]],
    ["assertTrue",  ["orders leave the unit where it is", { _u doFollow _e; _u doWatch _e; getPos _u isEqualTo [0,0,0] }]]
]
