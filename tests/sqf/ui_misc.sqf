// Screen geometry, map views, title layers, loading screen, hints and the
// commands that are documented no-ops without a renderer.
[
    ["assertEqual", ["the safe zone is centred on the 4:3 area", {
        [
            (safeZoneX + safeZoneW / 2) toFixed 5, (safeZoneY + safeZoneH / 2) toFixed 5,
            safeZoneW toFixed 5, safeZoneH toFixed 5, (safeZoneW / safeZoneH) toFixed 5,
            safeZoneXAbs == safeZoneX, safeZoneWAbs == safeZoneW
        ]
    }], ["0.50000", "0.50000", "1.90476", "1.42857", "1.33333", true, true]],

    ["assertEqual", ["pixel sizes and resolution", {
        [(pixelW * 1920) toFixed 5, (pixelH * 1080) toFixed 5, getResolution select [0, 4], (getResolution select 4) toFixed 3, getResolution select 5]
    }], [safeZoneW toFixed 5, safeZoneH toFixed 5, [1920, 1080, 1920, 1080], "1.778", 0.7]],

    ["assertEqual", ["mouse position", {
        private _start = getMousePosition;
        setMousePosition [0.2, 0.3];
        private _set = getMousePosition;
        private _c = (findDisplay 46) ctrlCreate ["RscText", 3000];
        _c ctrlSetPosition [0.1, 0.1, 0.4, 0.2];
        _c ctrlCommit 0;
        _c ctrlSetMousePosition [0.5, 0.5];
        private _onCtrl = getMousePosition apply { _x toFixed 3 };
        ctrlDelete _c;
        setMousePosition [0.5, 0.5];
        [_start, _set, _onCtrl, inputMouse 0]
    }], [[0.5, 0.5], [0.2, 0.3], ["0.300", "0.200"], 0]],

    ["assertEqual", ["3D view conversions without a camera", {
        [worldToScreen [100, 100, 0], screenToWorld [0.5, 0.5]]
    }], [[], [0, 0, 0]]],

    ["assertEqual", ["map world/screen conversions on the main map", {
        private _map = (findDisplay 12) displayCtrl 51;
        private _half = worldSize / 2;
        private _metresPerY = worldSize / safeZoneH;
        private _centre = _map ctrlMapWorldToScreen [_half, _half];
        private _offset = _map ctrlMapWorldToScreen [_half + 0.1 * _metresPerY * 4 / 3, _half - 0.1 * _metresPerY];
        private _back = _map ctrlMapScreenToWorld [0.6, 0.6];
        [
            _centre apply { _x toFixed 4 }, _offset apply { _x toFixed 4 },
            abs ((_back select 0) - (_half + 0.1 * _metresPerY * 4 / 3)) < 0.5, abs ((_back select 1) - (_half - 0.1 * _metresPerY)) < 0.5,
            count (_map posScreenToWorld [0.5, 0.5]), (_map posWorldToScreen [_half, _half]) apply { _x toFixed 4 },
            ctrlMapScale _map
        ]
    }], [["0.5000", "0.5000"], ["0.6000", "0.6000"], true, true, 3, ["0.5000", "0.5000"], 1]],

    ["assertEqual", ["ctrlMapAnim changes the view when committed", {
        private _map = (findDisplay 12) displayCtrl 51;
        _map ctrlMapAnimAdd [1, 0.5, [1000, 2000, 0]];
        private _pending = ctrlMapScale _map;
        ctrlMapAnimCommit _map;
        private _result = [_pending, ctrlMapScale _map, ctrlMapAnimDone _map, (_map ctrlMapWorldToScreen [1000, 2000]) apply { _x toFixed 4 }];
        _map ctrlMapAnimAdd [0, 0.1, [0, 0]];
        ctrlMapAnimClear _map;
        ctrlMapAnimCommit _map;
        _result pushBack (ctrlMapScale _map);
        mapAnimAdd [0, 1, [worldSize / 2, worldSize / 2]];
        mapAnimCommit;
        _result append [mapAnimDone, ctrlMapScale _map];
        mapAnimAdd [0, 0.2, [0, 0]];
        mapAnimClear;
        mapAnimCommit;
        _result pushBack (ctrlMapScale _map);
        _result
    }], [1, 0.5, true, ["0.5000", "0.5000"], 0.5, true, 1, 1]],

    ["assertEqual", ["map controls created by script use the world centre", {
        private _m = (findDisplay 46) ctrlCreate ["RscMapControl", 3001];
        _m ctrlSetPosition [0, 0, 1, 1];
        _m ctrlCommit 0;
        private _result = (_m ctrlMapScreenToWorld [0.5, 0.5]) apply { round _x };
        ctrlDelete _m;
        _result
    }], [worldSize / 2, worldSize / 2]],

    ["assertEqual", ["openMap toggles visibleMap and fires the Map event on change", {
        missionNamespace setVariable ["ui_test_map_events", []];
        private _id = addMissionEventHandler ["Map", { (missionNamespace getVariable "ui_test_map_events") pushBack _this }];
        private _start = visibleMap;
        private _opened = openMap true;
        private _open = [visibleMap, displayChild findDisplay 46 isEqualTo findDisplay 12];
        openMap true;
        openMap [false, false];
        removeMissionEventHandler ["Map", _id];
        [_start, _opened, _open, visibleMap, missionNamespace getVariable "ui_test_map_events"]
    }], [false, true, [true, true], false, [[true, false], [false, false]]]],

    ["assertEqual", ["showMap and the map gadgets", {
        private _start = shownMap;
        showMap false;
        private _hidden = shownMap;
        showMap true;
        [_start, _hidden, shownMap, visibleWatch, visibleCompass, visibleGPS]
    }], [true, false, true, false, false, false]],

    ["assertEqual", ["cutRsc creates the title display and runs its onLoad", {
        uiNamespace setVariable ["ui_test_hint", nil];
        uiNamespace setVariable ["ui_test_hint_unloaded", nil];
        private _count = count allDisplays;
        cutRsc ["ui_test_Hint", "PLAIN"];
        private _d = uiNamespace getVariable ["ui_test_hint", displayNull];
        private _shown = [isNull _d, ctrlText (_d displayCtrl 401), count allDisplays == _count];
        cutText ["", "PLAIN"];
        [_shown, isNull _d, uiNamespace getVariable ["ui_test_hint_unloaded", false]]
    }], [[false, "hint", true], true, true]],

    ["assertEqual", ["named and numbered layers are independent", {
        uiNamespace setVariable ["ui_test_hint", nil];
        "ui_test_layer" cutRsc ["ui_test_Hint", "PLAIN", 1, false];
        private _named = uiNamespace getVariable ["ui_test_hint", displayNull];
        3 cutRsc ["ui_test_Hint", "PLAIN"];
        private _numbered = uiNamespace getVariable ["ui_test_hint", displayNull];
        private _both = [isNull _named, isNull _numbered, _named isEqualTo _numbered];
        "ui_test_layer" cutFadeOut 0;
        private _afterNamed = [isNull _named, isNull _numbered];
        3 cutText ["text", "PLAIN"];
        [_both, _afterNamed, isNull _numbered]
    }], [[false, false, false], [true, false], true]],

    ["assertEqual", ["titleRsc, titleText and titleFadeOut share the title layer", {
        uiNamespace setVariable ["ui_test_hint", nil];
        titleRsc ["ui_test_Hint", "PLAIN"];
        private _d = uiNamespace getVariable ["ui_test_hint", displayNull];
        private _shown = isNull _d;
        titleText ["replaced", "PLAIN"];
        private _replaced = isNull _d;
        titleRsc ["ui_test_Hint", "PLAIN"];
        _d = uiNamespace getVariable ["ui_test_hint", displayNull];
        titleFadeOut 1;
        [_shown, _replaced, isNull _d]
    }], [false, true, true]],

    ["assertEqual", ["cutObj, titleObj and cutFadeOut clear their layers", {
        uiNamespace setVariable ["ui_test_hint", nil];
        cutRsc ["ui_test_Hint", "PLAIN"];
        private _d = uiNamespace getVariable ["ui_test_hint", displayNull];
        cutFadeOut 0.5;
        private _faded = isNull _d;
        5 cutRsc ["ui_test_Hint", "PLAIN"];
        _d = uiNamespace getVariable ["ui_test_hint", displayNull];
        5 cutObj ["SomeObject", "PLAIN"];
        private _replaced = isNull _d;
        cutObj ["SomeObject", "PLAIN"];
        titleObj ["SomeObject", "PLAIN"];
        [_faded, _replaced]
    }], [true, true]],

    ["assertEqual", ["closeDisplay removes a title resource from its layer, unloading it once", {
        uiNamespace setVariable ["ui_test_hint", nil];
        uiNamespace setVariable ["ui_test_hint_unloaded", nil];
        6 cutRsc ["ui_test_Hint", "PLAIN"];
        private _d = uiNamespace getVariable ["ui_test_hint", displayNull];
        private _shown = isNull _d;
        _d closeDisplay 1;
        private _closed = [isNull _d, uiNamespace getVariable ["ui_test_hint_unloaded", false]];
        uiNamespace setVariable ["ui_test_hint_unloaded", false];
        6 cutFadeOut 0;
        [_shown, _closed, uiNamespace getVariable ["ui_test_hint_unloaded", false]]
    }], [false, [true, true], false]],

    ["assertEqual", ["unknown title resources are ignored", {
        private _count = count allDisplays;
        cutRsc ["ui_test_NoSuchTitle", "PLAIN"];
        [count allDisplays == _count]
    }], [true]],

    ["assertEqual", ["loading screens", {
        startLoadingScreen ["Loading"];
        progressLoadingScreen 0.5;
        endLoadingScreen;
        startLoadingScreen ["Loading", "RscDisplayLoadMission"];
        endLoadingScreen;
        true
    }], true],

    ["assertEqual", ["drawing commands are accepted no-ops", {
        private _map = (findDisplay 12) displayCtrl 51;
        _map drawIcon ["icon.paa", [1, 1, 1, 1], [100, 100], 24, 24, 0, "", 0];
        _map drawLine [[0, 0], [100, 100], [1, 0, 0, 1]];
        _map drawEllipse [[100, 100], 50, 50, 0, [1, 1, 1, 1], ""];
        _map drawArrow [[0, 0], [100, 100], [1, 1, 1, 1]];
        _map drawRectangle [[100, 100], 50, 50, 0, [1, 1, 1, 1], ""];
        _map drawPolygon [[[0, 0], [10, 0], [0, 10]], [1, 1, 1, 1]];
        _map drawTriangle [[[0, 0], [10, 0], [0, 10]], [1, 1, 1, 1], "#(rgb,1,1,1)color(1,1,1,1)"];
        _map drawLink [[0, 0], [100, 100], [1, 1, 1, 1]];
        _map drawLocation (createLocation ["NameCity", [100, 100, 0], 10, 10]);
        drawLine3D [[0, 0, 0], [0, 0, 10], [1, 1, 1, 1]];
        drawIcon3D ["", [1, 1, 1, 1], [0, 0, 0], 1, 1, 0, "text"];
        drawLaser [[0, 0, 0], [0, 1, 0], [1, 0, 0, 1], [], 1, 1];
        true
    }], true],

    ["assertEqual", ["sound and camera commands are accepted no-ops", {
        playSound "ui_test_sound";
        playSound ["ui_test_sound", true];
        playSound3D ["a3\sounds_f\dummysound.wss", objNull, false, [0, 0, 0], 1, 1, 0];
        objNull cameraEffect ["internal", "back"];
        objNull cameraEffect ["terminate", "back"];
        camDestroy objNull;
        camUseNVG true;
        true setCamUseTI 0;
        camUseNVG false;
        false setCamUseTI 0;
        true
    }], true],

    ["assertEqual", ["input queries return idle defaults", {
        private _start = userInputDisabled;
        disableUserInput true;
        private _disabled = userInputDisabled;
        disableUserInput false;
        [_start, _disabled, userInputDisabled, actionKeys "MoveForward", inputAction "MoveForward", isGamePaused]
    }], [false, true, false, [], 0, false]],

    ["assertEqual", ["hints and grid references", {
        hintSilent "silent";
        hintSilent parseText "<t>silent</t>";
        "Title" hintC "text";
        "Title" hintC ["line 1", "line 2"];
        "Title" hintC parseText "<t>text</t>";
        [mapGridPosition [1234, 5678, 0], mapGridPosition [50, 99], mapGridPosition [-10, 120000], mapGridPosition objNull]
    }], ["012056", "000000", "000999", ""]]
]
