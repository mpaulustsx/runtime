// UI resources used by tests/sqf/ui_*.sqf (included from config.cpp).
// Class names carry a ui_test_ prefix so they cannot clash with other tests.
class ui_test_RscText
{
    type = 0;
    idc = -1;
    style = 0;
    x = 0;
    y = 0;
    w = 0.3;
    h = 0.04;
    text = "";
    font = "PuristaMedium";
    sizeEx = 0.05;
    colorText[] = { 1, 1, 1, 1 };
    colorBackground[] = { 0, 0, 0, 0 };
};
class ui_test_RscButton: ui_test_RscText
{
    type = 1;
    action = "uiNamespace setVariable ['ui_test_action', 'config']";
};
class ui_test_RscListBox: ui_test_RscText
{
    type = 5;
    w = 0.4;
    h = 0.5;
};
class ui_test_RscListNBox: ui_test_RscListBox
{
    type = 102;
    columns[] = { 0, 0.3, 0.6 };
};
class ui_test_RscControlsGroup
{
    type = 15;
    idc = -1;
    x = 0;
    y = 0;
    w = 1;
    h = 1;
    class controls {};
};
class ui_test_RscCustomGroup: ui_test_RscControlsGroup
{
    idc = 300;
    onLoad = "uiNamespace setVariable ['ui_test_group', _this select 0]";
    class controls
    {
        class Label: ui_test_RscText
        {
            idc = 301;
            text = "group label";
            onLoad = "uiNamespace setVariable ['ui_test_group_label', _this select 0]";
        };
    };
};

class ui_test_Dialog
{
    idd = 7100;
    movingEnable = 0;
    onLoad = "uiNamespace setVariable ['ui_test_dialog_load', _this]";
    onUnload = "uiNamespace setVariable ['ui_test_dialog_unload', [_this select 1, isNull (_this select 0), ctrlText ((_this select 0) displayCtrl 102)]]";
    class controlsBackground
    {
        class Background: ui_test_RscText
        {
            idc = 101;
            x = "safeZoneX";
            y = "safeZoneY";
            w = "safeZoneW";
            h = "safeZoneH";
            colorBackground[] = { 0, 0, 0, 0.5 };
        };
    };
    class controls
    {
        class Title: ui_test_RscText
        {
            idc = 102;
            text = "Title";
            tooltip = "Title tooltip";
            x = "0.1 + 0.05 * 2";
            y = "safeZoneY + 0.5 * pixelH";
            w = "0.25 max 0.5";
            colorText[] = { 1, 0, 0, 1 };
            onLoad = "uiNamespace setVariable ['ui_test_title_load', _this select 0]";
        };
        class OK: ui_test_RscButton
        {
            idc = 1;
            text = "OK";
        };
        class List: ui_test_RscListBox
        {
            idc = 103;
            onLBSelChanged = "uiNamespace setVariable ['ui_test_lbsel', _this select [1, 2]]";
        };
        class Table: ui_test_RscListNBox
        {
            idc = 104;
        };
        class Group: ui_test_RscControlsGroup
        {
            idc = 105;
            class controls
            {
                class Inner: ui_test_RscText
                {
                    idc = 106;
                    text = "inner";
                    x = 0.01;
                    onLoad = "uiNamespace setVariable ['ui_test_inner_parent', ctrlParentControlsGroup (_this select 0)]";
                };
            };
        };
    };
};

// onLoad fails half way; the control's own onLoad must still run.
class ui_test_FailingDialog
{
    idd = 7102;
    onLoad = "(uiNamespace getVariable 'ui_test_failing') pushBack 'display start'; [1, 2] select 5; (uiNamespace getVariable 'ui_test_failing') pushBack 'display end'";
    class controls
    {
        class Text: ui_test_RscText
        {
            idc = 701;
            onLoad = "(uiNamespace getVariable 'ui_test_failing') pushBack 'control'";
        };
    };
};

class ui_test_Child
{
    idd = 7101;
    class controls
    {
        class Text: ui_test_RscText
        {
            idc = 201;
            text = "child";
        };
    };
};

class RscTitles
{
    class ui_test_Hint
    {
        idd = -1;
        duration = 5;
        onLoad = "uiNamespace setVariable ['ui_test_hint', _this select 0]";
        onUnload = "uiNamespace setVariable ['ui_test_hint_unloaded', true]";
        class controls
        {
            class Text: ui_test_RscText
            {
                idc = 401;
                text = "hint";
            };
        };
    };
};
