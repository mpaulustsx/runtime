// Displays and dialogs: lifetime, lookup, hierarchy and identity.
// Dialog resources come from tests/ui_config.hpp.
[
    ["assertEqual", ["null handles", {
        [str controlNull, str displayNull, isNull controlNull, isNull displayNull, typeName controlNull, typeName displayNull, controlNull isEqualTo controlNull]
    }], ["No control", "No display", true, true, "CONTROL", "DISPLAY", true]],

    ["assertEqual", ["mission display 46 always exists", {
        private _d = findDisplay 46;
        [str _d, isNull _d, ctrlIDD _d, _d isEqualTo findDisplay 46, _d == findDisplay 46, ctrlIDD displayParent _d, isNull displayChild _d]
    }], ["Display #46", false, 46, true, true, -1, true]],

    ["assertEqual", ["main map display 12 holds the map control", {
        private _map = (findDisplay 12) displayCtrl 51;
        [isNull findDisplay 12, ctrlIDC _map, ctrlType _map, ctrlIDD ctrlParent _map, ctrlIDD displayParent findDisplay 12]
    }], [false, 51, 101, 12, 46]],

    ["assertEqual", ["unknown displays are null", {
        [isNull findDisplay 4242, isNull findDisplay -1, isNull findDisplay "nope", ctrlIDD displayNull, isNull (displayNull displayCtrl 1), allControls displayNull]
    }], [true, true, true, -1, true, []]],

    ["assertEqual", ["allDisplays lists the built-in displays", {
        allDisplays apply { ctrlIDD _x }
    }], [46, 12]],

    ["assertEqual", ["createDialog builds the dialog and runs onLoad synchronously", {
        uiNamespace setVariable ["ui_test_dialog_load", nil];
        uiNamespace setVariable ["ui_test_title_load", nil];
        private _ok = createDialog "ui_test_Dialog";
        private _d = findDisplay 7100;
        private _result = [
            _ok, dialog, str _d, ctrlIDD _d,
            (uiNamespace getVariable "ui_test_dialog_load") isEqualTo [_d],
            (uiNamespace getVariable "ui_test_title_load") isEqualTo (_d displayCtrl 102),
            ctrlIDD displayParent _d,
            displayChild findDisplay 46 isEqualTo _d,
            (allDisplays apply { ctrlIDD _x }) select [count allDisplays - 1, 1]
        ];
        closeDialog 0;
        _result
    }], [true, true, "Display #7100", 7100, true, true, 46, true, [7100]]],

    ["assertEqual", ["dialog controls come from controlsBackground and controls", {
        createDialog "ui_test_Dialog";
        private _d = findDisplay 7100;
        private _result = [
            allControls _d apply { ctrlIDC _x },
            allControls _d apply { ctrlClassName _x },
            ctrlIDD ctrlParent (_d displayCtrl 102),
            ctrlText (_d displayCtrl 102),
            ctrlType (_d displayCtrl 103),
            isNull (_d displayCtrl 999)
        ];
        closeDialog 0;
        _result
    }], [[101, 102, 1, 103, 104, 105, 106], ["Background", "Title", "OK", "List", "Table", "Group", "Inner"], 7100, "Title", 5, true]],

    ["assertEqual", ["controls groups own their nested controls", {
        uiNamespace setVariable ["ui_test_inner_parent", nil];
        createDialog "ui_test_Dialog";
        private _d = findDisplay 7100;
        private _group = _d displayCtrl 105;
        private _inner = _group controlsGroupCtrl 106;
        private _result = [
            ctrlIDC _inner,
            ctrlParentControlsGroup _inner isEqualTo _group,
            (uiNamespace getVariable "ui_test_inner_parent") isEqualTo _group,
            allControls _group apply { ctrlIDC _x },
            isNull ctrlParentControlsGroup _group,
            isNull (_group controlsGroupCtrl 101),
            _d displayCtrl 106 isEqualTo _inner,
            ctrlIDD ctrlParent _inner
        ];
        closeDialog 0;
        _result
    }], [106, true, true, [106], true, true, true, 7100]],

    ["assertEqual", ["closeDialog runs onUnload with the exit code while the display is alive", {
        uiNamespace setVariable ["ui_test_dialog_unload", nil];
        createDialog "ui_test_Dialog";
        private _d = findDisplay 7100;
        closeDialog 2;
        [uiNamespace getVariable "ui_test_dialog_unload", isNull _d, dialog, isNull findDisplay 7100, str _d]
    }], [[2, false, "Title"], true, false, true, "No display"]],

    ["assertEqual", ["closeDisplay closes a given display", {
        uiNamespace setVariable ["ui_test_dialog_unload", nil];
        createDialog "ui_test_Dialog";
        private _d = findDisplay 7100;
        _d closeDisplay 1;
        [(uiNamespace getVariable "ui_test_dialog_unload") select 0, isNull _d, dialog]
    }], [1, true, false]],

    ["assertEqual", ["the built-in displays cannot be closed", {
        (findDisplay 46) closeDisplay 0;
        (findDisplay 12) closeDisplay 0;
        [isNull findDisplay 46, isNull findDisplay 12]
    }], [false, false]],

    ["assertEqual", ["createDisplay opens a child display that closes with its parent", {
        createDialog "ui_test_Dialog";
        private _parent = findDisplay 7100;
        private _child = _parent createDisplay "ui_test_Child";
        private _result = [
            ctrlIDD _child,
            displayParent _child isEqualTo _parent,
            displayChild _parent isEqualTo _child,
            ctrlText (_child displayCtrl 201),
            findDisplay 7101 isEqualTo _child
        ];
        closeDialog 0;
        _result + [isNull _child, isNull _parent]
    }], [7101, true, true, "child", true, true, true]],

    ["assertEqual", ["missing dialog classes fail without a display", {
        private _count = count allDisplays;
        [createDialog "ui_test_NoSuchDialog", dialog, count allDisplays == _count, isNull ((findDisplay 46) createDisplay "ui_test_NoSuchDialog")]
    }], [false, false, true, true]],

    ["assertEqual", ["createDialog with a parent display", {
        createDialog "ui_test_Dialog";
        private _first = findDisplay 7100;
        private _ok = createDialog ["ui_test_Child", true];
        private _second = findDisplay 7101;
        private _result = [_ok, displayParent _second isEqualTo _first, dialog];
        closeDialog 0;
        closeDialog 0;
        _result + [dialog]
    }], [true, true, true, false]],

    ["assertEqual", ["closeDialog closes the topmost dialog first", {
        createDialog "ui_test_Dialog";
        createDialog "ui_test_Child";
        closeDialog 0;
        private _result = [isNull findDisplay 7101, isNull findDisplay 7100];
        closeDialog 0;
        _result
    }], [true, false]],

    ["assertEqual", ["display variables", {
        createDialog "ui_test_Dialog";
        private _d = findDisplay 7100;
        _d setVariable ["ui_test_var", 5];
        _d setVariable ["ui_test_other", "x"];
        private _result = [
            _d getVariable "ui_test_var",
            _d getVariable ["ui_test_missing", 7],
            isNil { _d getVariable "ui_test_missing" },
            ((allVariables _d) select { _x find "ui_test_" == 0 }) call { _this sort true; _this },
            (findDisplay 7100) getVariable "ui_test_var"
        ];
        closeDialog 0;
        _result + [displayNull getVariable ["ui_test_var", "default"]]
    }], [5, 7, true, ["ui_test_other", "ui_test_var"], 5, "default"]],

    ["assertEqual", ["display Unload handlers see the display and its variables", {
        createDialog "ui_test_Dialog";
        private _d = findDisplay 7100;
        _d setVariable ["ui_test_var", 9];
        missionNamespace setVariable ["ui_test_unload_seen", []];
        _d displayAddEventHandler ["Unload", {
            params ["_display", "_exitCode"];
            missionNamespace setVariable ["ui_test_unload_seen", [isNull _display, _display getVariable "ui_test_var", _exitCode, _thisEvent]];
        }];
        closeDialog 1;
        missionNamespace getVariable "ui_test_unload_seen"
    }], [false, 9, 1, "Unload"]],

    ["assertEqual", ["displays and controls compare by identity", {
        createDialog "ui_test_Dialog";
        private _d = findDisplay 7100;
        private _result = [
            _d isEqualTo findDisplay 7100,
            _d isEqualTo findDisplay 46,
            (_d displayCtrl 102) isEqualTo (_d displayCtrl 102),
            (_d displayCtrl 102) isEqualTo (_d displayCtrl 101),
            (_d displayCtrl 102) != (_d displayCtrl 101),
            [_d displayCtrl 102] find (_d displayCtrl 102)
        ];
        closeDialog 0;
        _result
    }], [true, false, true, false, true, 0]],

    ["assertEqual", ["an Unload handler closing its own display does not unload it again", {
        createDialog "ui_test_Dialog";
        private _d = findDisplay 7100;
        missionNamespace setVariable ["ui_test_unloads", []];
        _d displayAddEventHandler ["Unload", {
            params ["_display", "_exitCode"];
            private _seen = missionNamespace getVariable "ui_test_unloads";
            _seen pushBack ["display", _exitCode];
            // Bounded, so a VM that unloads again still terminates.
            if (count _seen < 20) then { _display closeDisplay 0; };
        }];
        (_d displayCtrl 102) ctrlAddEventHandler ["Unload", { (missionNamespace getVariable "ui_test_unloads") pushBack ["control", _this select 1] }];
        closeDialog 2;
        [missionNamespace getVariable "ui_test_unloads", isNull _d, uiNamespace getVariable "ui_test_dialog_unload" select 0]
    }], [[["display", 2], ["control", 2]], true, 2]],

    ["assertEqual", ["a child closing its closing parent does not unload the parent again", {
        createDialog "ui_test_Dialog";
        private _parent = findDisplay 7100;
        private _child = _parent createDisplay "ui_test_Child";
        missionNamespace setVariable ["ui_test_unloads", []];
        _parent displayAddEventHandler ["Unload", { (missionNamespace getVariable "ui_test_unloads") pushBack ["parent", _this select 1] }];
        _child displayAddEventHandler ["Unload", {
            (missionNamespace getVariable "ui_test_unloads") pushBack ["child", _this select 1];
            (displayParent (_this select 0)) closeDisplay 7;
        }];
        _parent closeDisplay 3;
        [missionNamespace getVariable "ui_test_unloads", isNull _parent, isNull _child]
    }], [[["child", 3], ["parent", 3]], true, true]]
]
