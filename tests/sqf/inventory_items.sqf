// Items in uniform/vest/backpack and the linked (assigned) item slots.
inv_fnc_newUnit = {
    private _g = createGroup west;
    "B_Soldier_F" createUnit [[0, 0, 0], _g];
    (units _g) select 0
};
inv_fnc_dressed = {
    private _u = call inv_fnc_newUnit;
    _u forceAddUniform "U_B_CombatUniform_mcam";
    _u addVest "V_PlateCarrier1_rgr";
    _u addBackpack "B_Kitbag_mcamo";
    _u
};
[
    ["assertEqual", { [uniform objNull, items objNull, assignedItems objNull, uniformItems objNull, uniformContainer objNull, hmd objNull, load objNull] }, ["", [], [], [], objNull, "", 0]],
    // wearables
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u forceAddUniform "U_B_CombatUniform_mcam";
        _u addUniform "U_B_CombatUniform_mcam_tshirt";
        _u addVest "V_Chestrig_khk";
        _u addBackpack "B_FieldPack_khk";
        _u addBackpackGlobal "B_Carryall_mcamo";
        _u addHeadgear "H_Cap_red";
        _u addGoggles "G_Shades_Black";
        [uniform _u, vest _u, backpack _u, headgear _u, goggles _u]
    }, ["U_B_CombatUniform_mcam_tshirt", "V_Chestrig_khk", "B_Carryall_mcamo", "H_Cap_red", "G_Shades_Black"]],
    ["assertEqual", {
        private _u = call inv_fnc_dressed;
        _u addHeadgear "H_HelmetB";
        _u addGoggles "G_Combat";
        removeUniform _u;
        removeVest _u;
        removeBackpackGlobal _u;
        removeHeadgear _u;
        removeGoggles _u;
        [uniform _u, vest _u, backpack _u, headgear _u, goggles _u, uniformContainer _u, vestContainer _u, backpackContainer _u]
    }, ["", "", "", "", "", objNull, objNull, objNull]],
    ["assertEqual", { private _u = call inv_fnc_dressed; removeAllContainers _u; [uniform _u, vest _u, backpack _u] }, ["", "", ""]],
    // addItem fills uniform, then vest, then backpack
    ["assertEqual", {
        private _u = call inv_fnc_dressed;
        _u addItem "FirstAidKit";
        _u addItemToVest "Medikit";
        _u addItemToBackpack "ToolKit";
        _u addItemToBackpack "30Rnd_65x39_caseless_mag";
        _u addItemToUniform "hgun_P07_F";
        [items _u, itemsWithMagazines _u, uniformItems _u, vestItems _u, backpackItems _u, backpackMagazines _u, weapons _u]
    }, [["FirstAidKit", "Medikit", "ToolKit"], ["FirstAidKit", "Medikit", "ToolKit", "30Rnd_65x39_caseless_mag"], ["FirstAidKit", "hgun_P07_F"], ["Medikit"], ["ToolKit", "30Rnd_65x39_caseless_mag"], ["30Rnd_65x39_caseless_mag"], []]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addItem "FirstAidKit";
        _u addVest "V_Chestrig_khk";
        _u addItem "Medikit";
        _u addItemToUniform "FirstAidKit";
        _u addItemToBackpack "FirstAidKit";
        [items _u, vestItems _u]
    }, [["Medikit"], ["Medikit"]]],
    // putting on a new container drops the content of the old one
    ["assertEqual", { private _u = call inv_fnc_dressed; _u addItemToVest "FirstAidKit"; _u addVest "V_PlateCarrier2_rgr"; vestItems _u }, []],
    ["assertEqual", {
        private _u = call inv_fnc_dressed;
        { _u addItemToUniform _x } forEach ["FirstAidKit", "FirstAidKit", "Chemlight_green"];
        { _u addItemToVest _x } forEach ["FirstAidKit", "Medikit"];
        _u addItemToBackpack "FirstAidKit";
        _u removeItemFromUniform "FirstAidKit";
        _u removeItemFromVest "Medikit";
        _u removeItemFromBackpack "Medikit";
        private _a = [uniformItems _u, vestItems _u, backpackItems _u];
        _u removeItem "FirstAidKit";
        private _b = items _u;
        _u removeItems "FirstAidKit";
        [_a, _b, itemsWithMagazines _u]
    }, [[["FirstAidKit", "Chemlight_green"], ["FirstAidKit"], ["FirstAidKit"]], ["FirstAidKit", "FirstAidKit"], ["Chemlight_green"]]],
    ["assertEqual", {
        private _u = call inv_fnc_dressed;
        { _u addItemToVest _x } forEach ["FirstAidKit", "30Rnd_65x39_caseless_mag", "HandGrenade"];
        _u addItemToBackpack "MineDetector";
        _u linkItem "ItemMap";
        removeAllItems _u;
        private _a = [items _u, magazines _u, assignedItems _u];
        _u addItemToVest "FirstAidKit";
        removeAllItemsWithMagazines _u;
        _a + [itemsWithMagazines _u]
    }, [[], ["30Rnd_65x39_caseless_mag", "HandGrenade"], ["ItemMap"], []]],
    ["assertEqual", {
        private _u = call inv_fnc_dressed;
        _u addItemToBackpack "FirstAidKit";
        _u addItemToBackpack "SmokeShell";
        clearAllItemsFromBackpack _u;
        [backpack _u, backpackItems _u]
    }, ["B_Kitbag_mcamo", []]],
    // capacity is unknown without config: there is always room in a container
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        private _none = [_u canAddItemToUniform "FirstAidKit", _u canAddItemToVest "FirstAidKit", _u canAddItemToBackpack "FirstAidKit", _u canAdd "FirstAidKit"];
        _u forceAddUniform "U_B_CombatUniform_mcam";
        [_none, [_u canAddItemToUniform "FirstAidKit", _u canAddItemToUniform ["FirstAidKit", 50], _u canAddItemToVest "FirstAidKit", _u canAdd ["FirstAidKit", 3]]]
    }, [[false, false, false, false], [true, true, false, true]]],
    // linked items
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        { _u linkItem _x } forEach ["ItemMap", "ItemGPS", "ItemRadio", "ItemCompass", "ItemWatch", "NVGoggles"];
        [assignedItems _u, hmd _u, (getUnitLoadout _u) select 9]
    }, [["ItemMap", "ItemCompass", "ItemWatch", "ItemRadio", "ItemGPS", "NVGoggles"], "NVGoggles", ["ItemMap", "ItemGPS", "ItemRadio", "ItemCompass", "ItemWatch", "NVGoggles"]]],
    // mod classes land in their slot by name: terminal, watch, compass, radio, night vision
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        { _u linkItem _x } forEach ["B_UavTerminal", "gm_watch_kosei_80", "gm_ge_army_conat2", "TFAR_anprc152", "rhs_1PN138"];
        [(getUnitLoadout _u) select 9, hmd _u]
    }, [["", "B_UavTerminal", "TFAR_anprc152", "gm_ge_army_conat2", "gm_watch_kosei_80", "rhs_1PN138"], "rhs_1PN138"]],
    // a newly linked item replaces the one in its slot
    ["assertEqual", { private _u = call inv_fnc_newUnit; _u linkItem "NVGoggles"; _u linkItem "NVGoggles_OPFOR"; assignedItems _u }, ["NVGoggles_OPFOR"]],
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u linkItem "ItemMap";
        _u linkItem "ItemCompass";
        _u unlinkItem "ItemMap";
        _u unlinkItem "ItemWatch";
        private _a = assignedItems _u;
        removeAllAssignedItems _u;
        [_a, assignedItems _u]
    }, [["ItemCompass"], []]],
    // removeAllAssignedItems works on assignedItems, which has the binocular (a weapon) too
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "Rangefinder";
        _u addWeapon "arifle_MX_F";
        _u linkItem "ItemMap";
        _u addHeadgear "H_HelmetB";
        _u selectWeapon "Rangefinder";
        private _a = [assignedItems _u, currentWeapon _u];
        removeAllAssignedItems _u;
        [_a, assignedItems _u, binocular _u, (getUnitLoadout _u) select 8, currentWeapon _u, headgear _u]
    }, [[["ItemMap", "Rangefinder"], "Rangefinder"], [], "", [], "arifle_MX_F", "H_HelmetB"]],
    // [unit, allItems, includeBinocs]
    ["assertEqual", {
        private _u = call inv_fnc_newUnit;
        _u addWeapon "Binocular";
        _u linkItem "ItemMap";
        _u addHeadgear "H_HelmetB";
        _u addGoggles "G_Combat";
        removeAllAssignedItems [_u, false, false];
        private _a = [assignedItems _u, headgear _u, goggles _u];
        _u linkItem "ItemCompass";
        removeAllAssignedItems [_u, true, true];
        [_a, [assignedItems _u, headgear _u, goggles _u]]
    }, [[["Binocular"], "H_HelmetB", "G_Combat"], [[], "", ""]]],
    // assignItem/unassignItem move items between inventory and slot
    ["assertEqual", {
        private _u = call inv_fnc_dressed;
        _u addItem "ItemRadio";
        _u assignItem "ItemRadio";
        private _a = [assignedItems _u, items _u];
        _u unassignItem "ItemRadio";
        _a + [assignedItems _u, items _u]
    }, [["ItemRadio"], [], [], ["ItemRadio"]]],
    // assignItem needs the item in the inventory
    ["assertEqual", { private _u = call inv_fnc_dressed; _u assignItem "ItemGPS"; assignedItems _u }, []],
    ["assertEqual", {
        private _u = call inv_fnc_dressed;
        _u linkItem "ItemWatch";
        _u addItem "ItemWatch";
        _u removeItem "ItemWatch";
        private _a = [assignedItems _u, items _u];
        _u removeItem "ItemWatch";
        _a + [assignedItems _u]
    }, [["ItemWatch"], [], []]],
    // the container objects share the worn container's content
    ["assertEqual", {
        private _u = call inv_fnc_dressed;
        private _c = uniformContainer _u;
        _c addItemCargoGlobal ["FirstAidKit", 2];
        _u addItemToUniform "Chemlight_green";
        [isNull _c, _c isEqualTo uniformContainer _u, uniformItems _u, getItemCargo _c, magazineCargo _c, typeOf _c]
    }, [false, true, ["FirstAidKit", "FirstAidKit", "Chemlight_green"], [["FirstAidKit"], [2]], ["Chemlight_green"], ""]],
    // deleting a unit deletes its containers: saved handles turn null right away
    ["assertEqual", {
        private _u = call inv_fnc_dressed;
        private _handles = [uniformContainer _u, vestContainer _u, backpackContainer _u];
        private _nested = (_handles select 2);
        _nested addBackpackCargoGlobal ["B_AssaultPack_mcamo", 1];
        _nested = (everyContainer _nested) select 0 select 1;
        private _before = (_handles + [_nested]) apply { isNull _x };
        deleteVehicle _u;
        [_before, (_handles + [_nested]) apply { isNull _x }]
    }, [[false, false, false, false], [true, true, true, true]]],
    // and the containers in a deleted crate's cargo
    ["assertEqual", {
        private _c = "Box_NATO_Wps_F" createVehicle [0, 0, 0];
        _c addBackpackCargoGlobal ["B_AssaultPack_mcamo", 1];
        private _b = firstBackpack _c;
        private _before = isNull _b;
        deleteVehicle _c;
        [_before, isNull _b]
    }, [false, true]],
    // deleting a container object leaves the unit's container alone
    ["assertEqual", {
        private _u = call inv_fnc_dressed;
        private _c = uniformContainer _u;
        _c addItemCargoGlobal ["FirstAidKit", 1];
        deleteVehicle _c;
        [uniform _u, uniformItems _u, itemCargo (uniformContainer _u)]
    }, ["U_B_CombatUniform_mcam", ["FirstAidKit"], ["FirstAidKit"]]],
    ["assertEqual", {
        private _u = call inv_fnc_dressed;
        (vestContainer _u) addMagazineCargoGlobal ["30Rnd_65x39_caseless_mag", 2];
        (backpackContainer _u) addWeaponCargoGlobal ["arifle_MX_F", 1];
        [vestItems _u, backpackItems _u, unitBackpack _u isEqualTo backpackContainer _u, firstBackpack _u isEqualTo backpackContainer _u]
    }, [["30Rnd_65x39_caseless_mag", "30Rnd_65x39_caseless_mag"], ["arifle_MX_F"], true, true]],
    ["assertEqual", {
        private _u = call inv_fnc_dressed;
        private _b = backpackContainer _u;
        private _near = nearestObjects [[0, 0, 0], [], 1000];
        [_u in _near, _b in _near]
    }, [true, false]],
    ["assertEqual", {
        private _u = call inv_fnc_dressed;
        private _e = everyContainer _u;
        [count _e, _e apply { _x select 0 }, (_e select 2 select 1) isEqualTo backpackContainer _u]
    }, [3, ["U_B_CombatUniform_mcam", "V_PlateCarrier1_rgr", "B_Kitbag_mcamo"], true]],
    // masses are config only: everything weighs nothing without it
    ["assertEqual", {
        private _u = call inv_fnc_dressed;
        _u addItemToVest "FirstAidKit";
        [load _u, loadAbs _u, loadUniform _u, loadVest _u, loadBackpack _u, maxLoad _u]
    }, [0, 0, 0, 0, 0, 1000]]
]
