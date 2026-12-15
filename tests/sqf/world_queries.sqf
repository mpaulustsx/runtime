// Object and location queries on the headless world. Objects created here
// have no config (the classname check is off), so type filters only know
// "", "All", "AllVehicles", the class name and the unit fallback
// "Man"/"CAManBase"/"Land".
[
    ["assertEqual", ["objects created without config keep their class name", {
        private _truck = "B_Truck_01_transport_F" createVehicle [7000, 7000, 0];
        private _unit = (createGroup west) createUnit ["B_Soldier_F", [7001, 7000, 0], [], 0, "NONE"];
        private _agent = createAgent ["C_man_1", [7002, 7000, 0], [], 0, "NONE"];
        private _simple = createSimpleObject ["Land_Wall_F", [7003, 7000, 0]];
        private _old = "B_MRAP_01_F" createVehicle [7004, 7000, 0];
        private _r = [
            typeOf _truck, typeOf _unit, typeOf _agent, typeOf _simple, typeOf _old,
            ((str _truck) find "B_Truck_01_transport_F") > 0
        ];
        { deleteVehicle _x } forEach [_truck, _unit, _agent, _simple, _old];
        _r
    }], ["B_Truck_01_transport_F", "B_Soldier_F", "C_man_1", "Land_Wall_F", "B_MRAP_01_F", true]],
    ["assertEqual", ["type filters match the class name and AllVehicles without config", {
        private _truck = "B_Truck_01_transport_F" createVehicle [7000, 7000, 0];
        private _unit = (createGroup west) createUnit ["B_Soldier_F", [7001, 7000, 0], [], 0, "NONE"];
        private _r = [
            nearestObjects [[7000, 7000, 0], ["B_Truck_01_transport_F"], 5] isEqualTo [_truck],
            nearestObjects [[7000, 7000, 0], ["b_truck_01_transport_f"], 5] isEqualTo [_truck],
            nearestObjects [[7000, 7000, 0], ["allVehicles", "ThingX"], 5, true] isEqualTo [_truck, _unit],
            ([7000, 7000, 0] nearObjects ["AllVehicles", 14]) isEqualTo [_truck, _unit],
            nearestObject [[7000, 7000, 0], "B_Truck_01_transport_F"] isEqualTo _truck,
            ([7000, 7000, 0] nearEntities ["Land", 5]) isEqualTo [_unit],
            ([7000, 7000, 0] nearEntities ["B_Soldier_F", 5]) isEqualTo [_unit],
            _truck in entities "B_Truck_01_transport_F",
            ([7000, 7000, 0] nearEntities [["Car", "Tank", "Air", "Ship"], 5]) isEqualTo []
        ];
        deleteVehicle _truck;
        deleteVehicle _unit;
        _r
    }], [true, true, true, true, true, true, true, true, true]],
    ["assertEqual", ["isKindOf without config agrees with the type filters", {
        private _truck = "B_Truck_01_transport_F" createVehicle [7000, 7000, 0];
        private _unit = (createGroup west) createUnit ["B_Soldier_F", [7001, 7000, 0], [], 0, "NONE"];
        private _r = [
            _truck isKindOf "B_Truck_01_transport_F",
            _truck isKindOf "b_truck_01_transport_f",
            _truck isKindOf "AllVehicles",
            _truck isKindOf "All",
            _truck isKindOf "Car",
            _truck isKindOf "Man",
            _unit isKindOf "B_Soldier_F",
            _unit isKindOf "CAManBase",
            _unit isKindOf "Man",
            _unit isKindOf "Land",
            _unit isKindOf "AllVehicles",
            _unit isKindOf "Car",
            objNull isKindOf "Man"
        ];
        deleteVehicle _truck;
        deleteVehicle _unit;
        _r
    }], [true, true, true, true, false, false, true, true, true, true, true, false, false]],
    ["assertEqual", ["nearObjects with a radius returns the objects sorted by distance", {
        private _a = "Box_F" createVehicle [7000, 7000, 0];
        private _b = "Box_F" createVehicle [7010, 7000, 0];
        private _c = "Box_F" createVehicle [7003, 7000, 0];
        private _r = [
            ([7000, 7000, 0] nearObjects 15) isEqualTo [_a, _c, _b],
            ([7000, 7000, 0] nearObjects 5) isEqualTo [_a, _c],
            (_b nearObjects 8) isEqualTo [_b, _c],
            ([7000, 7000, 0] nearObjects ["All", 15]) isEqualTo [_a, _c, _b],
            [7000, 7000, 0] nearObjects ["House", 15]
        ];
        { deleteVehicle _x } forEach [_a, _b, _c];
        _r
    }], [true, true, true, true, []]],
    ["assertEqual", ["nearObjects is 3D, nearEntities is 2D", {
        private _a = "Box_F" createVehicle [7000, 7000, 0];
        _a setPosATL [7000, 7000, 100];
        private _r = [count ([7000, 7000, 0] nearObjects 50), count ([7000, 7000, 0] nearEntities 50)];
        deleteVehicle _a;
        _r
    }], [0, 1]],
    ["assertEqual", ["nearEntities type filters", {
        private _box = "Box_F" createVehicle [7000, 7000, 0];
        private _man = createAgent ["C_man_1", [7000, 7005, 0], [], 0, "NONE"];
        private _r = [
            ([7000, 7000, 0] nearEntities 10) isEqualTo [_box, _man],
            ([7000, 7000, 0] nearEntities ["CAManBase", 10]) isEqualTo [_man],
            ([7000, 7000, 0] nearEntities [["Man", "Car"], 10]) isEqualTo [_man],
            ([7000, 7000, 0] nearEntities ["Tank", 10]) isEqualTo []
        ];
        deleteVehicle _box;
        deleteVehicle _man;
        _r
    }], [true, true, true, true]],
    ["assertEqual", ["entities and vehicles", {
        private _box = "Box_F" createVehicle [7000, 7000, 0];
        private _man = createAgent ["C_man_1", [7000, 7005, 0], [], 0, "NONE"];
        private _r = [
            _box in entities "",
            _man in entities "",
            _man in entities "CAManBase",
            _box in entities "CAManBase",
            _man in entities [["Man"], [], false, false],
            _man in entities [[], ["Man"], false, false],
            _box in vehicles,
            _man in vehicles
        ];
        deleteVehicle _box;
        deleteVehicle _man;
        _r
    }], [true, true, true, false, true, false, true, false]],
    ["assertEqual", ["entities are returned in creation order", {
        private _a = "Box_F" createVehicle [7000, 7000, 0];
        private _b = "Box_F" createVehicle [7000, 7000, 0];
        private _all = entities "";
        private _r = (_all find _a) < (_all find _b);
        deleteVehicle _a;
        deleteVehicle _b;
        _r
    }], true],
    ["assertEqual", ["attachedObjects and detach", {
        private _veh = "Box_F" createVehicle [7000, 7000, 0];
        private _cargo = "Box_F" createVehicle [7000, 7000, 0];
        _cargo attachTo [_veh, [0, 1, 0]];
        private _attached = attachedObjects _veh;
        detach _cargo;
        private _r = [_attached isEqualTo [_cargo], attachedObjects _veh, isNull attachedTo _cargo, attachedObjects objNull];
        deleteVehicle _veh;
        deleteVehicle _cargo;
        _r
    }], [true, [], true, []]],
    ["assertEqual", ["calculatePath creates an agent at the start position", {
        private _agent = calculatePath ["man", "AWARE", [10, 20, 0], [30, 40, 0]];
        private _r = [isNull _agent, getPosATL _agent];
        deleteVehicle _agent;
        _r
    }], [false, [10, 20, 0]]],
    ["assertEqual", ["nearestObject of a position returns the closest object", {
        private _a = "Box_F" createVehicle [7000, 7000, 0];
        private _b = "Box_F" createVehicle [7004, 7000, 0];
        private _r = [nearestObject [7003, 7000, 0] isEqualTo _b, nearestObject [7001, 7000] isEqualTo _a, isNull nearestObject [[7000, 7000, 0], "House"]];
        deleteVehicle _a;
        deleteVehicle _b;
        _r
    }], [true, true, true]],
    ["assertEqual", ["nearestObjects type filters", {
        private _a = "Box_F" createVehicle [7000, 7000, 0];
        private _b = createAgent ["C_man_1", [7004, 7000, 0], [], 0, "NONE"];
        private _r = [
            nearestObjects [[7000, 7000, 0], [], 10] isEqualTo [_a, _b],
            nearestObjects [[7000, 7000, 0], ["All"], 10] isEqualTo [_a, _b],
            nearestObjects [[7005, 7000, 0], ["All"], 10] isEqualTo [_b, _a],
            nearestObjects [[7000, 7000, 0], ["Man"], 10] isEqualTo [_b],
            nearestObjects [[7000, 7000, 0], ["House"], 10],
            nearestObjects [[7000, 7000, 0], ["House"], 10, true]
        ];
        deleteVehicle _a;
        deleteVehicle _b;
        _r
    }], [true, true, true, true, [], []]],
    ["assertEqual", ["object queries do not find units sitting in a vehicle", {
        private _veh = "B_Truck_01_transport_F" createVehicle [7000, 7000, 0];
        private _unit = (createGroup west) createUnit ["B_Soldier_F", [7001, 7000, 0], [], 0, "NONE"];
        _unit moveInDriver _veh;
        private _mounted = [
            vehicle _unit isEqualTo _veh,
            nearestObjects [[7000, 7000, 0], ["Man"], 10],
            nearestObjects [[7000, 7000, 0], [], 10, true] isEqualTo [_veh],
            [7000, 7000, 0] nearObjects ["CAManBase", 10],
            ([7000, 7000, 0] nearObjects 10) isEqualTo [_veh],
            isNull nearestObject [[7000, 7000, 0], "B_Soldier_F"]
        ];
        moveOut _unit;
        _unit setPos [7001, 7000, 0];
        private _dismounted = [
            nearestObjects [[7000, 7000, 0], ["Man"], 10] isEqualTo [_unit],
            ([7000, 7000, 0] nearObjects ["CAManBase", 10]) isEqualTo [_unit]
        ];
        deleteVehicle _unit;
        deleteVehicle _veh;
        [_mounted, _dismounted]
    }], [[true, [], true, [], true, true], [true, true]]],
    ["assertEqual", ["nearestObjects and nearestObject take a 2D position", {
        private _a = "Box_F" createVehicle [7000, 7000, 0];
        private _b = "Box_F" createVehicle [7004, 7000, 0];
        private _r = [
            nearestObjects [[7003, 7000], [], 5, true] isEqualTo [_b, _a],
            nearestObjects [[7003, 7000], ["Box_F"], 5] isEqualTo [_b, _a],
            nearestObject [[7001, 7000], "Box_F"] isEqualTo _a,
            ([7003, 7000] nearestObject "Box_F") isEqualTo _b
        ];
        deleteVehicle _a;
        deleteVehicle _b;
        _r
    }], [true, true, true, true]],
    ["assertEqual", ["boundingBoxReal includes the bounding sphere diameter", {
        private _a = "Box_F" createVehicle [7000, 7000, 0];
        private _bb = boundingBoxReal _a;
        private _r = [count _bb, round ((_bb select 2) * 1000)];
        deleteVehicle _a;
        _r
    }], [3, 9644]],
    ["assertEqual", ["location properties round trip", {
        private _loc = createLocation ["NameVillage", [10, 10, 0], 5, 6];
        _loc setSize [7, 8];
        _loc setText "Kavala";
        _loc setType "NameCity";
        _loc setDirection 45;
        _loc setPosition [20, 30, 0];
        private _r = [size _loc, text _loc, type _loc, direction _loc, locationPosition _loc, className _loc];
        deleteLocation _loc;
        _r
    }], [[7, 8], "Kavala", "NameCity", 45, [20, 30, 0], ""]],
    ["assertEqual", ["location getters on locationNull", {
        [size locationNull, text locationNull, direction locationNull, locationPosition locationNull, className locationNull]
    }], [[0, 0], "", 0, [0, 0, 0], ""]],
    ["assertEqual", ["setName is read back by name, apart from text", {
        private _loc = createLocation ["NameVillage", [10, 10, 0], 5, 6];
        private _before = name _loc;
        _loc setName "Pyrgos";
        _loc setText "Kavala";
        private _r = [_before, name _loc, text _loc];
        deleteLocation _loc;
        _r
    }], ["", "Pyrgos", "Kavala"]],
    ["assertEqual", ["name locationNull", { name locationNull }], ""],
    ["assertEqual", ["named scripted locations as string holders (gps_core hashTable)", {
        private _make = { params ["_name"]; private _loc = createLocation ["fakeTown", [0, 0, 0], 0, 0]; _loc setName _name; _loc };
        private _temp = "temp" call _make;
        private _kept = "kept" call _make;
        {
            if (name _x isEqualTo "temp") then { deleteLocation _x };
        } forEach (nearestLocations [[0, 0, 0], ["fakeTown"], 1]);
        private _left = nearestLocations [[0, 0, 0], ["fakeTown"], 1];
        private _r = [isNull _temp, _left isEqualTo [_kept], name _kept];
        deleteLocation _kept;
        _r
    }], [true, true, "kept"]],
    ["assertEqual", ["nearestLocations filters by type and radius, nearest first", {
        private _far = createLocation ["NameCity", [7090, 7000, 0], 5, 5];
        private _near = createLocation ["NameVillage", [7010, 7000, 0], 5, 5];
        private _r = [
            nearestLocations [[7000, 7000, 0], ["NameCity", "NameVillage"], 100] isEqualTo [_near, _far],
            nearestLocations [[7000, 7000, 0], ["namecity"], 100] isEqualTo [_far],
            nearestLocations [[7000, 7000, 0], [], 50] isEqualTo [_near],
            nearestLocations [[7000, 7000, 0], ["NameCity", "NameVillage"], 100, [7100, 7000, 0]] isEqualTo [_far, _near],
            nearestLocations [[7000, 7000, 0], ["Airport"], 1000]
        ];
        deleteLocation _far;
        deleteLocation _near;
        _r
    }], [true, true, true, true, []]],
    ["assertEqual", ["nearestLocation", {
        private _a = createLocation ["NameCity", [7090, 7000, 0], 5, 5];
        private _b = createLocation ["NameVillage", [7010, 7000, 0], 5, 5];
        private _r = [nearestLocation [[7000, 7000, 0], ""] isEqualTo _b, nearestLocation [[7000, 7000, 0], "NameCity"] isEqualTo _a, isNull nearestLocation [[7000, 7000, 0], "Airport"]];
        deleteLocation _a;
        deleteLocation _b;
        _r
    }], [true, true, true]]
]
