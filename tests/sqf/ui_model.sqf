// ctrlModel/ctrlSetModel and ctrlModelScale/ctrlSetModelScale: the setters
// keep their value on the control, the getters fall back to the config
// of the CT_OBJECT* types 80..83 (model, scale), then to "" and 1.
configparse__ '
class ui_model_RscObject
{
    type = 80;
    idc = -1;
    model = "\A3\Weapons_F\Ammo\mag_univ.p3d";
    scale = 0.25;
    x = 0; y = 0; z = 0.2;
};
class ui_model_RscObjectZoom: ui_model_RscObject { type = 82; scale = 2; };
class ui_model_RscObjectBare { type = 81; idc = -1; };
class ui_model_RscText { type = 0; idc = -1; text = ""; scale = 3; model = "\x\text.p3d"; };
';
[
    ["assertEqual", ["the config model and scale of an object control", {
        private _c = (findDisplay 46) ctrlCreate ["ui_model_RscObject", -1];
        private _zoom = (findDisplay 46) ctrlCreate ["ui_model_RscObjectZoom", -1];
        [ctrlModel _c, ctrlModelScale _c, ctrlModel _zoom, ctrlModelScale _zoom]
    }], ["\A3\Weapons_F\Ammo\mag_univ.p3d", 0.25, "\A3\Weapons_F\Ammo\mag_univ.p3d", 2]],
    ["assertEqual", ["defaults without config values", {
        private _bare = (findDisplay 46) ctrlCreate ["ui_model_RscObjectBare", -1];
        [ctrlModel _bare, ctrlModelScale _bare]
    }], ["", 1]],
    ["assertEqual", ["the setters win over the config, at once and repeatedly", {
        private _c = (findDisplay 46) ctrlCreate ["ui_model_RscObject", -1];
        _c ctrlSetModel "\x\first.p3d";
        _c ctrlSetModelScale 4;
        private _first = [ctrlModel _c, ctrlModelScale _c];
        _c ctrlSetModel "";
        _c ctrlSetModelScale 0.5;
        [_first, [ctrlModel _c, ctrlModelScale _c]]
    }], [["\x\first.p3d", 4], ["", 0.5]]],
    ["assertEqual", ["a control of another type has no config model or scale, but keeps the set ones", {
        private _c = (findDisplay 46) ctrlCreate ["ui_model_RscText", -1];
        private _before = [ctrlModel _c, ctrlModelScale _c];
        _c ctrlSetModel "\x\other.p3d";
        _c ctrlSetModelScale 0.75;
        [_before, [ctrlModel _c, ctrlModelScale _c]]
    }], [["", 1], ["\x\other.p3d", 0.75]]],
    ["assertEqual", ["controlNull", {
        controlNull ctrlSetModel "\x\null.p3d";
        controlNull ctrlSetModelScale 2;
        [ctrlModel controlNull, ctrlModelScale controlNull]
    }], ["", 1]]
]
