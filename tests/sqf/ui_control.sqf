// Control properties: creation, text, geometry, visibility, colours, fonts,
// button actions and variables. Resources come from tests/ui_config.hpp.
[
    ["assertEqual", ["ctrlCreate from config", {
        private _c = (findDisplay 46) ctrlCreate ["ui_test_RscText", 1234];
        private _result = [str _c, ctrlIDC _c, ctrlType _c, ctrlStyle _c, ctrlClassName _c, ctrlIDD ctrlParent _c, isNull _c, (findDisplay 46) displayCtrl 1234 isEqualTo _c];
        ctrlDelete _c;
        _result
    }], ["Control #1234", 1234, 0, 0, "ui_test_RscText", 46, false, true]],

    ["assertEqual", ["the ctrlCreate idc replaces the config idc", {
        private _c = (findDisplay 46) ctrlCreate ["ui_test_RscCustomGroup", -1];
        private _result = [ctrlIDC _c, ctrlType _c, ctrlIDC (_c controlsGroupCtrl 301), ctrlText (_c controlsGroupCtrl 301)];
        ctrlDelete _c;
        _result
    }], [-1, 15, 301, "group label"]],

    ["assertEqual", ["ctrlCreate runs onLoad of the control and of its nested controls", {
        uiNamespace setVariable ["ui_test_group", nil];
        uiNamespace setVariable ["ui_test_group_label", nil];
        private _c = (findDisplay 46) ctrlCreate ["ui_test_RscCustomGroup", -1];
        private _result = [
            (uiNamespace getVariable "ui_test_group") isEqualTo _c,
            (uiNamespace getVariable "ui_test_group_label") isEqualTo (_c controlsGroupCtrl 301)
        ];
        ctrlDelete _c;
        _result
    }], [true, true]],

    ["assertEqual", ["ctrlCreate inside a controls group", {
        private _group = (findDisplay 46) ctrlCreate ["ui_test_RscControlsGroup", 500];
        private _child = (findDisplay 46) ctrlCreate ["ui_test_RscText", 501, _group];
        private _result = [ctrlParentControlsGroup _child isEqualTo _group, _group controlsGroupCtrl 501 isEqualTo _child, allControls _group apply { ctrlIDC _x }];
        ctrlDelete _group;
        _result + [isNull _child]
    }], [true, true, [501], true]],

    ["assertEqual", ["engine base classes need no config", {
        private _d = findDisplay 46;
        private _types = ["RscText", "RscButton", "RscEdit", "RscListBox", "RscCombo", "RscProgress", "RscStructuredText", "RscControlsGroup", "RscListNBox", "RscTree", "RscCheckBox", "RscMapControl"] apply {
            private _c = _d ctrlCreate [_x, -1];
            private _t = ctrlType _c;
            ctrlDelete _c;
            _t
        };
        _types
    }], [0, 1, 2, 5, 4, 8, 13, 15, 102, 12, 77, 101]],

    ["assertEqual", ["ctrlDelete removes the control", {
        private _c = (findDisplay 46) ctrlCreate ["ui_test_RscText", 1235];
        private _first = ctrlDelete _c;
        [_first, isNull _c, ctrlIDC _c, isNull ((findDisplay 46) displayCtrl 1235), ctrlDelete _c, ctrlDelete controlNull]
    }], [true, true, -1, true, false, false]],

    ["assertEqual", ["controlNull defaults", {
        [ctrlIDC controlNull, ctrlType controlNull, ctrlClassName controlNull, ctrlText controlNull, ctrlPosition controlNull, ctrlShown controlNull, ctrlEnabled controlNull, isNull ctrlParent controlNull, ctrlTooltip controlNull, ctrlFade controlNull]
    }], [-1, -1, "", "", [0, 0, 0, 0], false, false, true, "", 0]],

    ["assertEqual", ["config properties are applied", {
        createDialog "ui_test_Dialog";
        private _t = (findDisplay 7100) displayCtrl 102;
        private _bg = (findDisplay 7100) displayCtrl 101;
        private _pos = ctrlPosition _t;
        private _result = [
            ctrlText _t, ctrlTooltip _t, ctrlTextColor _t, ctrlBackgroundColor _bg, ctrlFontHeight _t,
            (_pos select 0) toFixed 4, ((_pos select 1) - (safeZoneY + 0.5 * pixelH)) toFixed 4, _pos select 2, _pos select 3,
            ctrlPosition _bg isEqualTo [safeZoneX, safeZoneY, safeZoneW, safeZoneH]
        ];
        closeDialog 0;
        _result
    }], ["Title", "Title tooltip", [1, 0, 0, 1], [0, 0, 0, 0.5], 0.05, "0.2000", "0.0000", 0.5, 0.04, true]],

    ["assertEqual", ["ctrlSetText and ctrlText", {
        private _c = (findDisplay 46) ctrlCreate ["ui_test_RscText", 1236];
        _c ctrlSetText "hello";
        private _a = ctrlText _c;
        createDialog "ui_test_Dialog";
        ctrlSetText [102, "by idc"];
        private _b = [ctrlText 102, ctrlText ((findDisplay 7100) displayCtrl 102), ctrlText 4242];
        closeDialog 0;
        ctrlDelete _c;
        [_a, _b]
    }], ["hello", ["by idc", "by idc", ""]]],

    ["assertEqual", ["ctrlSetStructuredText is separate from ctrlText", {
        private _c = (findDisplay 46) ctrlCreate ["RscStructuredText", 1237];
        private _empty = ctrlTextHeight _c;
        _c ctrlSetStructuredText parseText "<t size='2'>big</t>";
        private _result = [ctrlText _c, _empty, ctrlTextHeight _c > 0];
        ctrlDelete _c;
        _result
    }], ["", 0, true]],

    ["assertEqual", ["text metrics measure the last of ctrlSetText and ctrlSetStructuredText", {
        private _c = (findDisplay 46) ctrlCreate ["RscStructuredText", 1244];
        _c ctrlSetFontHeight 0.04;
        _c ctrlSetPosition [0, 0, 1, 1];
        _c ctrlCommit 0;
        _c ctrlSetStructuredText parseText "line1<br/>line2<br/>line3<br/>line4";
        private _structured = ctrlTextHeight _c;
        _c ctrlSetText "one line";
        private _plain = [ctrlText _c, ctrlTextHeight _c];
        _c ctrlSetStructuredText parseText "";
        private _emptyStructured = ctrlTextHeight _c;
        ctrlDelete _c;
        [_structured toFixed 2, _plain select 0, (_plain select 1) toFixed 2, _emptyStructured]
    }], ["0.16", "one line", "0.04", 0]],

    ["assertEqual", ["tooltips", {
        private _c = (findDisplay 46) ctrlCreate ["ui_test_RscText", 1238];
        _c ctrlSetTooltip "tip";
        private _result = [ctrlTooltip _c];
        ctrlDelete _c;
        _result
    }], ["tip"]],

    ["assertEqual", ["positions are pending until ctrlCommit", {
        private _c = (findDisplay 46) ctrlCreate ["ui_test_RscText", 1239];
        _c ctrlSetPosition [0.1, 0.2, 0.3, 0.4];
        private _before = ctrlPosition _c;
        _c ctrlCommit 0.5;
        private _after = ctrlPosition _c;
        _c ctrlSetPosition [0.5, 0.6];
        _c ctrlCommit 0;
        private _moved = ctrlPosition _c;
        _c ctrlSetPositionX 0.01;
        _c ctrlSetPositionY 0.02;
        _c ctrlSetPositionW 0.03;
        _c ctrlSetPositionH 0.04;
        _c ctrlCommit 0;
        private _result = [_before, _after, ctrlCommitted _c, _moved, ctrlPosition _c, [ctrlPositionX _c, ctrlPositionY _c, ctrlPositionW _c, ctrlPositionH _c]];
        ctrlDelete _c;
        _result
    }], [[0, 0, 0.3, 0.04], [0.1, 0.2, 0.3, 0.4], true, [0.5, 0.6, 0.3, 0.4], [0.01, 0.02, 0.03, 0.04], [0.01, 0.02, 0.03, 0.04]]],

    ["assertEqual", ["fade and scale commit like positions", {
        private _c = (findDisplay 46) ctrlCreate ["ui_test_RscText", 1240];
        _c ctrlSetFade 0.5;
        private _before = ctrlFade _c;
        _c ctrlCommit 0;
        private _after = ctrlFade _c;
        _c ctrlSetFade 3;
        _c ctrlCommit 0;
        private _clamped = ctrlFade _c;
        _c ctrlSetScale 2;
        _c ctrlCommit 0;
        private _result = [_before, _after, _clamped, ctrlScale _c];
        ctrlDelete _c;
        _result
    }], [0, 0.5, 1, 2]],

    ["assertEqual", ["show and enable", {
        createDialog "ui_test_Dialog";
        private _c = (findDisplay 7100) displayCtrl 102;
        private _start = [ctrlShown _c, ctrlVisible 102, ctrlEnabled _c, ctrlEnabled 102];
        _c ctrlShow false;
        _c ctrlEnable false;
        private _off = [ctrlShown _c, ctrlVisible 102, ctrlEnabled _c, ctrlEnabled 102];
        ctrlShow [102, true];
        ctrlEnable [102, true];
        private _on = [ctrlShown _c, ctrlEnabled _c];
        closeDialog 0;
        [_start, _off, _on, ctrlVisible 102, ctrlEnabled 102]
    }], [[true, true, true, true], [false, false, false, false], [true, true], false, false]],

    ["assertEqual", ["focus", {
        createDialog "ui_test_Dialog";
        private _d = findDisplay 7100;
        ctrlSetFocus (_d displayCtrl 103);
        private _result = [focusedCtrl _d isEqualTo (_d displayCtrl 103), isNull focusedCtrl displayNull];
        closeDialog 0;
        _result
    }], [true, true]],

    ["assertEqual", ["colours", {
        private _c = (findDisplay 46) ctrlCreate ["ui_test_RscText", 1241];
        _c ctrlSetTextColor [0.1, 0.2, 0.3, 0.4];
        _c ctrlSetBackgroundColor [0.5, 0.6, 0.7, 0.8];
        _c ctrlSetForegroundColor [1, 0, 1, 1];
        _c ctrlSetActiveColor [0, 1, 0, 1];
        _c ctrlSetTextColorSecondary [1, 1, 0, 1];
        _c ctrlSetDisabledColor [0, 0, 0, 1];
        _c ctrlSetTooltipColorBox [1, 1, 1, 1];
        _c ctrlSetTooltipColorShade [0, 0, 0, 0.5];
        _c ctrlSetTooltipColorText [1, 1, 1, 1];
        private _result = [ctrlTextColor _c, ctrlBackgroundColor _c, ctrlForegroundColor _c, ctrlTextColor controlNull];
        ctrlDelete _c;
        _result
    }], [[0.1, 0.2, 0.3, 0.4], [0.5, 0.6, 0.7, 0.8], [1, 0, 1, 1], [0, 0, 0, 0]]],

    ["assertEqual", ["fonts and text metrics", {
        private _c = (findDisplay 46) ctrlCreate ["ui_test_RscText", 1242];
        _c ctrlSetFont "EtelkaMonospacePro";
        _c ctrlSetFontHeight 0.1;
        _c ctrlSetText "abcd";
        private _width = ctrlTextWidth _c;
        _c ctrlSetText "";
        private _empty = ctrlTextWidth _c;
        private _c2 = (findDisplay 46) ctrlCreate ["RscStructuredText", 1243];
        _c2 ctrlSetFontHeight 0.04;
        _c2 ctrlSetPosition [0, 0, 1, 1];
        _c2 ctrlCommit 0;
        _c2 ctrlSetStructuredText parseText "one<br/>two<br/>three";
        private _height = ctrlTextHeight _c2;
        private _result = [ctrlFontHeight _c, _width toFixed 3, _empty, _height toFixed 3];
        ctrlDelete _c;
        ctrlDelete _c2;
        _result
    }], [0.1, "0.200", 0, "0.120"]],

    ["assertEqual", ["button actions run through ctrlActivate", {
        uiNamespace setVariable ["ui_test_action", nil];
        createDialog "ui_test_Dialog";
        private _ok = (findDisplay 7100) displayCtrl 1;
        private _config = buttonAction _ok;
        ctrlActivate _ok;
        private _ran = uiNamespace getVariable "ui_test_action";
        _ok buttonSetAction "uiNamespace setVariable ['ui_test_action', 'script']";
        ctrlActivate _ok;
        private _ran2 = uiNamespace getVariable "ui_test_action";
        buttonSetAction [1, "uiNamespace setVariable ['ui_test_action', 'idc']"];
        private _byIdc = buttonAction 1;
        _ok ctrlEnable false;
        ctrlActivate _ok;
        private _disabled = uiNamespace getVariable "ui_test_action";
        closeDialog 0;
        [_config, _ran, _ran2, _byIdc, _disabled]
    }], ["uiNamespace setVariable ['ui_test_action', 'config']", "config", "script", "uiNamespace setVariable ['ui_test_action', 'idc']", "script"]],

    ["assertEqual", ["control variables", {
        private _c = (findDisplay 46) ctrlCreate ["ui_test_RscText", 1244];
        _c setVariable ["ui_test_a", [1, 2]];
        private _result = [
            _c getVariable "ui_test_a",
            _c getVariable ["ui_test_b", "default"],
            allVariables _c,
            ((findDisplay 46) displayCtrl 1244) getVariable "ui_test_a"
        ];
        ctrlDelete _c;
        _result + [controlNull getVariable ["ui_test_a", 0]]
    }], [[1, 2], "default", ["ui_test_a"], [1, 2], 0]],

    ["assertEqual", ["closing a display deletes its controls", {
        createDialog "ui_test_Dialog";
        private _c = (findDisplay 7100) displayCtrl 102;
        closeDialog 0;
        [isNull _c, ctrlIDC _c, ctrlText _c, str _c]
    }], [true, -1, "", "No control"]]
]
