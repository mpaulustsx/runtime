// List boxes, list n-boxes, trees, progress bars, sliders and check boxes.
// The [idc, ...] forms address the topmost dialog, so the controls live on a
// dialog opened by the first test and closed by the last one.
[
    ["assertTrue", ["open the host dialog", { createDialog "ui_test_Child" }]],

    ["assertEqual", ["lbAdd, lbSize, lbText and lbClear", {
        private _l = (findDisplay 7101) ctrlCreate ["RscListBox", 2000];
        private _indices = [_l lbAdd "alpha", _l lbAdd "beta", _l lbAdd "gamma"];
        private _result = [_indices, lbSize _l, _l lbText 1, lbText [2000, 2], _l lbText 7, lbCurSel _l];
        lbClear _l;
        ctrlDelete _l;
        _result + [lbSize _l]
    }], [[0, 1, 2], 3, "beta", "gamma", "", -1, 0]],

    ["assertEqual", ["lbClear by idc and lbDelete", {
        private _l = (findDisplay 7101) ctrlCreate ["RscListBox", 2001];
        { _l lbAdd _x } forEach ["a", "b", "c", "d"];
        _l lbDelete 1;
        private _afterDelete = [lbSize _l, _l lbText 1];
        lbClear 2001;
        private _result = [_afterDelete, lbSize _l];
        ctrlDelete _l;
        _result
    }], [[3, "c"], 0]],

    ["assertEqual", ["item data, values, pictures, tooltips and colours", {
        private _l = (findDisplay 7101) ctrlCreate ["RscListBox", 2002];
        _l lbAdd "item";
        _l lbSetData [0, "payload"];
        _l lbSetValue [0, 42];
        _l lbSetPicture [0, "a.paa"];
        _l lbSetPictureRight [0, "b.paa"];
        _l lbSetTooltip [0, "tip"];
        _l lbSetColor [0, [1, 0, 0, 1]];
        _l lbSetColorRight [0, [0, 1, 0, 1]];
        _l lbSetTextRight [0, "right"];
        _l lbSetText [0, "renamed"];
        _l lbSetSelectColor [0, [1, 1, 1, 1]];
        _l lbSetSelectColorRight [0, [1, 1, 1, 1]];
        _l lbSetPictureColor [0, [1, 1, 1, 1]];
        _l lbSetPictureColorSelected [0, [1, 1, 1, 1]];
        _l lbSetPictureColorDisabled [0, [1, 1, 1, 1]];
        _l lbSetPictureRightColor [0, [1, 1, 1, 1]];
        _l lbSetPictureRightColorSelected [0, [1, 1, 1, 1]];
        _l lbSetPictureRightColorDisabled [0, [1, 1, 1, 1]];
        private _result = [
            _l lbData 0, _l lbValue 0, _l lbPicture 0, _l lbPictureRight 0, _l lbTooltip 0,
            _l lbColor 0, _l lbColorRight 0, _l lbTextRight 0, _l lbText 0,
            lbData [2002, 0], lbValue [2002, 0], lbPicture [2002, 0], lbText [2002, 0],
            _l lbData 5, _l lbValue 5
        ];
        lbSetData [2002, 0, "by idc"];
        lbSetValue [2002, 0, 7];
        _result append [_l lbData 0, _l lbValue 0];
        ctrlDelete _l;
        _result
    }], ["payload", 42, "a.paa", "b.paa", "tip", [1, 0, 0, 1], [0, 1, 0, 1], "right", "renamed", "payload", 42, "a.paa", "renamed", "", 0, "by idc", 7]],

    ["assertEqual", ["lbSetCurSel and lbCurSel", {
        private _l = (findDisplay 7101) ctrlCreate ["RscListBox", 2003];
        { _l lbAdd _x } forEach ["a", "b", "c"];
        _l lbSetCurSel 2;
        private _a = [lbCurSel _l, lbCurSel 2003, lbSelection _l];
        lbSetCurSel [2003, 0];
        private _b = lbCurSel _l;
        _l lbSetCurSel -1;
        private _result = [_a, _b, lbCurSel _l];
        ctrlDelete _l;
        _result
    }], [[2, 2, [2]], 0, -1]],

    ["assertEqual", ["multi selection", {
        private _l = (findDisplay 7101) ctrlCreate ["RscListBox", 2004];
        { _l lbAdd _x } forEach ["a", "b", "c"];
        _l lbSetSelected [0, true];
        _l lbSetSelected [2, true];
        private _a = [lbSelection _l, _l lbIsSelected 0, _l lbIsSelected 1, _l lbIsSelected 2];
        _l lbSetSelected [0, false];
        private _result = [_a, lbSelection _l];
        ctrlDelete _l;
        _result
    }], [[[0, 2], true, false, true], [2]]],

    ["assertEqual", ["LBSelChanged fires from config and handlers when the selection changes", {
        uiNamespace setVariable ["ui_test_lbsel", nil];
        createDialog "ui_test_Dialog";
        private _l = (findDisplay 7100) displayCtrl 103;
        { _l lbAdd _x } forEach ["a", "b"];
        missionNamespace setVariable ["ui_test_lb_events", []];
        _l ctrlAddEventHandler ["LBSelChanged", { (missionNamespace getVariable "ui_test_lb_events") pushBack (_this select 1) }];
        _l lbSetCurSel 1;
        _l lbSetCurSel 1;
        _l lbSetCurSel 0;
        private _result = [uiNamespace getVariable "ui_test_lbsel", missionNamespace getVariable "ui_test_lb_events"];
        closeDialog 0;
        _result
    }], [[0, [0]], [1, 0]]],

    ["assertEqual", ["lbSort and lbSortByValue keep the selection on its item", {
        private _l = (findDisplay 7101) ctrlCreate ["RscListBox", 2005];
        { private _i = _l lbAdd (_x select 0); _l lbSetValue [_i, _x select 1] } forEach [["b", 2], ["c", 1], ["a", 3]];
        _l lbSetCurSel 0;
        lbSort _l;
        private _asc = [[0, 1, 2] apply { _l lbText _x }, lbCurSel _l];
        lbSort [_l, "DESC"];
        private _desc = [0, 1, 2] apply { _l lbText _x };
        lbSortByValue _l;
        private _byValue = [0, 1, 2] apply { _l lbText _x };
        ctrlDelete _l;
        [_asc, _desc, _byValue]
    }], [[["a", "b", "c"], 1], ["c", "b", "a"], ["c", "b", "a"]]],

    ["assertEqual", ["lnbAddRow, lnbSize, lnbText and lnbClear", {
        createDialog "ui_test_Dialog";
        private _t = (findDisplay 7100) displayCtrl 104;
        private _rows = [_t lnbAddRow ["r0c0", "r0c1", "r0c2"], _t lnbAddRow ["r1c0"]];
        private _result = [
            _rows, lnbSize _t, _t lnbText [0, 1], lnbText [104, [0, 2]], _t lnbText [1, 2], _t lnbText [5, 0],
            lnbGetColumnsPosition _t, lnbCurSelRow _t
        ];
        lnbClear _t;
        _result pushBack (lnbSize _t);
        closeDialog 0;
        _result
    }], [[0, 1], [2, 3], "r0c1", "r0c2", "", "", [0, 0.3, 0.6], -1, [0, 3]]],

    ["assertEqual", ["list n-box cell data", {
        private _t = (findDisplay 7101) ctrlCreate ["RscListNBox", 2006];
        _t lnbSetColumnsPos [0, 0.5];
        _t lnbAddRow ["a", "b"];
        _t lnbSetText [[0, 1], "B"];
        _t lnbSetTextRight [[0, 1], "right"];
        _t lnbSetData [[0, 0], "data"];
        _t lnbSetValue [[0, 0], 5];
        _t lnbSetPicture [[0, 0], "p.paa"];
        _t lnbSetPictureRight [[0, 0], "pr.paa"];
        _t lnbSetTooltip [[0, 0], "tip"];
        _t lnbSetColor [[0, 1], [1, 0, 0, 1]];
        _t lnbSetColorRight [[0, 1], [0, 0, 1, 1]];
        _t lnbSetPictureColor [[0, 0], [1, 1, 1, 1]];
        _t lnbSetPictureColorRight [[0, 0], [1, 1, 1, 1]];
        _t lnbSetPictureColorSelected [[0, 0], [1, 1, 1, 1]];
        _t lnbSetPictureColorSelectedRight [[0, 0], [1, 1, 1, 1]];
        private _result = [
            _t lnbText [0, 1], _t lnbTextRight [0, 1], _t lnbData [0, 0], _t lnbValue [0, 0],
            _t lnbPicture [0, 0], _t lnbPictureRight [0, 0], _t lnbColor [0, 1], _t lnbColorRight [0, 1],
            lnbData [2006, [0, 0]], lnbValue [2006, [0, 0]], lnbText [2006, [0, 1]], lnbSize _t
        ];
        lnbSetData [2006, [0, 1], "idc"];
        _result pushBack (_t lnbData [0, 1]);
        ctrlDelete _t;
        _result
    }], ["B", "right", "data", 5, "p.paa", "pr.paa", [1, 0, 0, 1], [0, 0, 1, 1], "data", 5, "B", [1, 2], "idc"]],

    ["assertEqual", ["lnbSetCurSelRow, lnbDeleteRow and columns", {
        private _t = (findDisplay 7101) ctrlCreate ["RscListNBox", 2007];
        _t lnbSetColumnsPos [0, 0.5];
        { _t lnbAddRow [_x] } forEach ["a", "b", "c"];
        _t lnbSetCurSelRow 2;
        private _sel = [lnbCurSelRow _t, lnbCurSelRow 2007];
        _t lnbDeleteRow 0;
        private _deleted = [lnbSize _t, _t lnbText [0, 0], lnbCurSelRow _t];
        private _col = _t lnbAddColumn 0.75;
        private _cols = lnbGetColumnsPosition _t;
        _t lnbDeleteColumn 1;
        private _result = [_sel, _deleted, _col, _cols, lnbGetColumnsPosition _t];
        ctrlDelete _t;
        _result
    }], [[2, 2], [[2, 2], "b", 1], 2, [0, 0.5, 0.75], [0, 0.75]]],

    ["assertEqual", ["lnbSort and lnbSortByValue", {
        private _t = (findDisplay 7101) ctrlCreate ["RscListNBox", 2008];
        _t lnbSetColumnsPos [0, 0.5];
        { private _r = _t lnbAddRow [_x select 0, _x select 1]; _t lnbSetValue [[_r, 1], _x select 2] } forEach [["x", "b", 3], ["y", "c", 1], ["z", "a", 2]];
        _t lnbSort [1, false];
        private _asc = [0, 1, 2] apply { _t lnbText [_x, 0] };
        _t lnbSort [1, true];
        private _desc = [0, 1, 2] apply { _t lnbText [_x, 0] };
        _t lnbSortByValue [1, false];
        private _byValue = [0, 1, 2] apply { _t lnbText [_x, 0] };
        ctrlDelete _t;
        [_asc, _desc, _byValue]
    }], [["z", "x", "y"], ["y", "x", "z"], ["y", "z", "x"]]],

    ["assertEqual", ["tree items", {
        private _tv = (findDisplay 7101) ctrlCreate ["RscTree", 2009];
        private _a = _tv tvAdd [[], "root A"];
        private _b = _tv tvAdd [[], "root B"];
        private _a0 = _tv tvAdd [[0], "child A0"];
        private _a1 = _tv tvAdd [[0], "child A1"];
        _tv tvSetData [[0, 1], "data"];
        _tv tvSetValue [[0, 1], 3];
        _tv tvSetPicture [[0, 1], "p.paa"];
        _tv tvSetPictureRight [[0, 1], "pr.paa"];
        _tv tvSetTooltip [[0, 1], "tip"];
        _tv tvSetText [[1], "renamed B"];
        _tv tvSetColor [[0], [1, 0, 0, 1]];
        _tv tvSetPictureColor [[0], [1, 1, 1, 1]];
        _tv tvSetPictureColorSelected [[0], [1, 1, 1, 1]];
        _tv tvSetPictureColorDisabled [[0], [1, 1, 1, 1]];
        _tv tvSetPictureRightColor [[0], [1, 1, 1, 1]];
        _tv tvSetPictureRightColorSelected [[0], [1, 1, 1, 1]];
        _tv tvSetPictureRightColorDisabled [[0], [1, 1, 1, 1]];
        _tv tvSetSelectColor [[0], [1, 1, 1, 1]];
        private _result = [
            [_a, _b, _a0, _a1], _tv tvCount [], _tv tvCount [0], tvCount [2009, [1]],
            _tv tvText [0, 1], _tv tvText [1], _tv tvData [0, 1], _tv tvValue [0, 1],
            _tv tvPicture [0, 1], _tv tvPictureRight [0, 1], _tv tvTooltip [0, 1],
            tvText [2009, [0, 0]], _tv tvText [5]
        ];
        _tv tvDelete [0, 0];
        _result append [_tv tvCount [0], _tv tvText [0, 0]];
        tvClear _tv;
        _result pushBack (_tv tvCount []);
        ctrlDelete _tv;
        _result
    }], [[0, 1, 0, 1], 2, 2, 0, "child A1", "renamed B", "data", 3, "p.paa", "pr.paa", "tip", "child A0", "", 1, "child A1", 0]],

    ["assertEqual", ["tree selection fires TreeSelChanged", {
        private _tv = (findDisplay 7101) ctrlCreate ["RscTree", 2010];
        _tv tvAdd [[], "a"];
        _tv tvAdd [[0], "a0"];
        missionNamespace setVariable ["ui_test_tv_events", []];
        _tv ctrlAddEventHandler ["TreeSelChanged", { (missionNamespace getVariable "ui_test_tv_events") pushBack (_this select 1) }];
        private _start = tvCurSel _tv;
        _tv tvSetCurSel [0, 0];
        _tv tvSetCurSel [0, 0];
        private _result = [_start, tvCurSel _tv, tvCurSel 2010, missionNamespace getVariable "ui_test_tv_events"];
        ctrlDelete _tv;
        _result
    }], [[], [0, 0], [0, 0], [[0, 0]]]],

    ["assertEqual", ["tree sorting and expansion", {
        private _tv = (findDisplay 7101) ctrlCreate ["RscTree", 2011];
        { private _i = _tv tvAdd [[], _x select 0]; _tv tvSetValue [[_i], _x select 1] } forEach [["b", 1], ["c", 3], ["a", 2]];
        _tv tvSort [[], false];
        private _asc = [0, 1, 2] apply { _tv tvText [_x] };
        _tv tvSort [[], true];
        private _desc = [0, 1, 2] apply { _tv tvText [_x] };
        _tv tvSortByValue [[], false];
        private _byValue = [0, 1, 2] apply { _tv tvText [_x] };
        _tv tvExpand [0];
        _tv tvCollapse [0];
        tvExpandAll _tv;
        tvCollapseAll _tv;
        ctrlDelete _tv;
        [_asc, _desc, _byValue]
    }], [["a", "b", "c"], ["c", "b", "a"], ["b", "a", "c"]]],

    ["assertEqual", ["progress bars", {
        private _p = (findDisplay 7101) ctrlCreate ["RscProgress", 2012];
        private _start = progressPosition _p;
        _p progressSetPosition 0.25;
        private _set = progressPosition _p;
        _p progressSetPosition 2;
        private _result = [_start, _set, progressPosition _p, progressPosition controlNull];
        ctrlDelete _p;
        _result
    }], [0, 0.25, 1, 0]],

    ["assertEqual", ["sliders", {
        private _s = (findDisplay 7101) ctrlCreate ["RscSlider", 2013];
        private _defaults = [sliderRange _s, sliderSpeed _s, sliderPosition _s];
        _s sliderSetRange [10, 20];
        _s sliderSetPosition 15;
        _s sliderSetSpeed [2, 5];
        private _set = [sliderRange _s, sliderPosition _s, sliderSpeed _s, sliderPosition 2013];
        _s sliderSetPosition 50;
        private _result = [_defaults, _set, sliderPosition _s];
        ctrlDelete _s;
        _result
    }], [[[0, 10], [1, 3], 0], [[10, 20], 15, [2, 5], 15], 20]],

    ["assertEqual", ["check boxes", {
        private _c = (findDisplay 7101) ctrlCreate ["RscCheckBox", 2014];
        private _start = cbChecked _c;
        _c cbSetChecked true;
        private _a = [cbChecked _c, ctrlChecked _c];
        _c ctrlSetChecked false;
        private _b = cbChecked _c;
        _c ctrlSetChecked [1, true];
        private _result = [_start, _a, _b, _c ctrlChecked 1, _c ctrlChecked 0];
        ctrlDelete _c;
        _result
    }], [false, [true, true], false, true, false]],

    ["assertEqual", ["list commands on controlNull return defaults", {
        [lbSize controlNull, lbCurSel controlNull, controlNull lbText 0, lnbSize controlNull, controlNull tvCount [], tvCurSel controlNull, controlNull lbAdd "x", lbSize 4242, lbText [4242, 0]]
    }], [0, -1, "", [0, 0], 0, [], -1, 0, ""]],

    ["assertEqual", ["the [idc, ...] forms only see the topmost dialog", {
        private _l = (findDisplay 46) ctrlCreate ["RscListBox", 2099];
        _l lbAdd "on 46";
        private _result = [lbSize 2099, lbText [2099, 0], _l lbText 0];
        ctrlDelete _l;
        _result
    }], [0, "", "on 46"]],

    ["assertFalse", ["close the host dialog", { closeDialog 0; dialog }]]
]
