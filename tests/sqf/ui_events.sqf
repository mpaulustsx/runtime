// Control and display event handlers on real CONTROL/DISPLAY values.
[
    ["assertEqual", ["ctrlAddEventHandler handlers get _this, _thisEvent and _thisEventHandler, newest first", {
        private _c = (findDisplay 46) ctrlCreate ["RscButton", 4000];
        missionNamespace setVariable ["ui_test_events", []];
        private _first = _c ctrlAddEventHandler ["MouseEnter", { (missionNamespace getVariable "ui_test_events") pushBack [_this select 1, _thisEvent, _thisEventHandler] }];
        private _second = _c ctrlAddEventHandler ["MouseEnter", { (missionNamespace getVariable "ui_test_events") pushBack ["second", _thisEventHandler] }];
        triggerEvent__ ["control", _c, "MouseEnter", [_c, "payload"]];
        private _result = [_first, _second, missionNamespace getVariable "ui_test_events"];
        ctrlDelete _c;
        _result
    }], [0, 1, [["second", 1], ["payload", "MouseEnter", 0]]]],

    ["assertEqual", ["handlers follow the control, not the handle value", {
        createDialog "ui_test_Dialog";
        missionNamespace setVariable ["ui_test_events", []];
        ((findDisplay 7100) displayCtrl 102) ctrlAddEventHandler ["SetFocus", { (missionNamespace getVariable "ui_test_events") pushBack ctrlIDC (_this select 0) }];
        triggerEvent__ ["control", (findDisplay 7100) displayCtrl 102, "SetFocus", [(findDisplay 7100) displayCtrl 102]];
        triggerEvent__ ["control", (findDisplay 7100) displayCtrl 101, "SetFocus", [(findDisplay 7100) displayCtrl 101]];
        closeDialog 0;
        missionNamespace getVariable "ui_test_events"
    }], [102]],

    ["assertEqual", ["ctrlRemoveEventHandler and ctrlRemoveAllEventHandlers", {
        private _c = (findDisplay 46) ctrlCreate ["RscButton", 4001];
        missionNamespace setVariable ["ui_test_events", []];
        private _a = _c ctrlAddEventHandler ["MouseExit", { (missionNamespace getVariable "ui_test_events") pushBack "a" }];
        private _b = _c ctrlAddEventHandler ["MouseExit", { (missionNamespace getVariable "ui_test_events") pushBack "b" }];
        _c ctrlRemoveEventHandler ["MouseExit", _a];
        triggerEvent__ ["control", _c, "MouseExit", [_c]];
        _c ctrlRemoveAllEventHandlers "MouseExit";
        triggerEvent__ ["control", _c, "MouseExit", [_c]];
        private _result = missionNamespace getVariable "ui_test_events";
        ctrlDelete _c;
        _result
    }], ["b"]],

    ["assertEqual", ["ctrlSetEventHandler replaces the scripted string handler", {
        private _c = (findDisplay 46) ctrlCreate ["RscButton", 4002];
        missionNamespace setVariable ["ui_test_events", []];
        _c ctrlSetEventHandler ["ButtonDown", "(missionNamespace getVariable 'ui_test_events') pushBack 'first'"];
        _c ctrlSetEventHandler ["ButtonDown", "(missionNamespace getVariable 'ui_test_events') pushBack 'second'"];
        triggerEvent__ ["control", _c, "ButtonDown", [_c]];
        private _result = missionNamespace getVariable "ui_test_events";
        ctrlDelete _c;
        _result
    }], ["second"]],

    ["assertEqual", ["ctrlActivate fires the ButtonClick handlers before the action", {
        private _c = (findDisplay 46) ctrlCreate ["RscButton", 4003];
        missionNamespace setVariable ["ui_test_events", []];
        _c ctrlAddEventHandler ["ButtonClick", { (missionNamespace getVariable "ui_test_events") pushBack ["click", ctrlIDC (_this select 0)] }];
        _c buttonSetAction "(missionNamespace getVariable 'ui_test_events') pushBack ['action']";
        ctrlActivate _c;
        private _result = missionNamespace getVariable "ui_test_events";
        ctrlDelete _c;
        _result
    }], [["click", 4003], ["action"]]],

    ["assertEqual", ["display event handlers", {
        createDialog "ui_test_Dialog";
        private _d = findDisplay 7100;
        missionNamespace setVariable ["ui_test_events", []];
        private _id = _d displayAddEventHandler ["KeyDown", { (missionNamespace getVariable "ui_test_events") pushBack [ctrlIDD (_this select 0), _this select 1, _thisEvent]; true }];
        triggerEvent__ ["display", _d, "KeyDown", [_d, 28, false, false, false]];
        _d displayRemoveEventHandler ["KeyDown", _id];
        triggerEvent__ ["display", _d, "KeyDown", [_d, 29, false, false, false]];
        _d displaySetEventHandler ["KeyUp", "(missionNamespace getVariable 'ui_test_events') pushBack 'keyup'"];
        triggerEvent__ ["display", findDisplay 7100, "KeyUp", [_d, 28, false, false, false]];
        _d displayRemoveAllEventHandlers "KeyUp";
        closeDialog 0;
        [_id, missionNamespace getVariable "ui_test_events"]
    }], [0, [[7100, 28, "KeyDown"], "keyup"]]],

    ["assertEqual", ["display handlers do not leak between displays", {
        createDialog "ui_test_Dialog";
        missionNamespace setVariable ["ui_test_events", []];
        (findDisplay 7100) displayAddEventHandler ["MouseMoving", { (missionNamespace getVariable "ui_test_events") pushBack ctrlIDD (_this select 0) }];
        triggerEvent__ ["display", findDisplay 46, "MouseMoving", [findDisplay 46, 0, 0]];
        triggerEvent__ ["display", findDisplay 7100, "MouseMoving", [findDisplay 7100, 0, 0]];
        closeDialog 0;
        missionNamespace getVariable "ui_test_events"
    }], [7100]],

    ["assertEqual", ["control Unload handlers run when the display closes", {
        createDialog "ui_test_Dialog";
        missionNamespace setVariable ["ui_test_events", []];
        ((findDisplay 7100) displayCtrl 102) ctrlAddEventHandler ["Unload", { (missionNamespace getVariable "ui_test_events") pushBack [ctrlIDC (_this select 0), _this select 1] }];
        closeDialog 2;
        missionNamespace getVariable "ui_test_events"
    }], [[102, 2]]],

    ["assertEqual", ["legacy control setters dispatch with _thisEvent", {
        private _control = (findDisplay 46) ctrlCreate ["RscText", 4004];
        missionNamespace setVariable ["sqfvm_legacy_control_events", []];
        _control onDoubleClick "(missionNamespace getVariable 'sqfvm_legacy_control_events') pushBack [_thisEvent, _this]";
        _control onShowNewObject "(missionNamespace getVariable 'sqfvm_legacy_control_events') pushBack [_thisEvent, _this]";
        triggerEvent__ ["control", _control, "onDoubleClick", [1]];
        triggerEvent__ ["control", _control, "onShowNewObject", [2]];
        ctrlDelete _control;
        missionNamespace getVariable "sqfvm_legacy_control_events"
    }], [["onDoubleClick", [1]], ["onShowNewObject", [2]]]],

    ["assertEqual", ["handlers on a deleted control are gone with it", {
        private _c = (findDisplay 46) ctrlCreate ["RscButton", 4005];
        missionNamespace setVariable ["ui_test_events", []];
        _c ctrlAddEventHandler ["MouseEnter", { (missionNamespace getVariable "ui_test_events") pushBack 1 }];
        ctrlDelete _c;
        private _new = (findDisplay 46) ctrlCreate ["RscButton", 4005];
        triggerEvent__ ["control", _new, "MouseEnter", [_new]];
        ctrlDelete _new;
        missionNamespace getVariable "ui_test_events"
    }], []]
]
