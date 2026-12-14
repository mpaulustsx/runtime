// Orientation, model space transforms and positions on the flat headless world
// (terrain height 0, no water, ASL == ATL == AGL, model centre == position).
// Vectors are compared after "apply { round (_x * 1000) }" to avoid float noise.
[
    ["assertEqual", ["vectorDir/vectorUp of a new object face north, upright", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        private _r = [vectorDir _o, vectorUp _o];
        deleteVehicle _o;
        _r
    }], [[0, 1, 0], [0, 0, 1]]],
    ["assertEqual", ["vectorDir follows setDir", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        _o setDir 90;
        private _r = [(vectorDir _o) apply { round (_x * 1000) }, (vectorDirVisual _o) apply { round (_x * 1000) }, getDirVisual _o];
        deleteVehicle _o;
        _r
    }], [[1000, 0, 0], [1000, 0, 0], 90]],
    ["assertEqual", ["setVectorDir changes getDir and keeps the object upright", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        _o setVectorDir [0, -5, 0];
        private _r = [(vectorDir _o) apply { round (_x * 1000) }, round getDir _o, (vectorUp _o) apply { round (_x * 1000) }];
        deleteVehicle _o;
        _r
    }], [[0, -1000, 0], 180, [0, 0, 1000]]],
    ["assertEqual", ["setVectorDirAndUp normalises and is read back", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        _o setVectorDirAndUp [[1, 1, 0], [0, 0, 2]];
        private _r = [(vectorDir _o) apply { round (_x * 1000) }, (vectorUp _o) apply { round (_x * 1000) }, round getDir _o];
        deleteVehicle _o;
        _r
    }], [[707, 707, 0], [0, 0, 1000], 45]],
    ["assertEqual", ["setVectorUp tilts the object and keeps its heading", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        _o setDir 90;
        _o setVectorUp [0, 1, 0];
        private _r = [(vectorDir _o) apply { round (_x * 1000) }, (vectorUp _o) apply { round (_x * 1000) }, round getDir _o];
        deleteVehicle _o;
        _r
    }], [[1000, 0, 0], [0, 1000, 0], 90]],
    ["assertEqual", ["setDir after setVectorDirAndUp resets the tilt", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        _o setVectorDirAndUp [[0, 1, 0], [1, 0, 0]];
        _o setDir 0;
        private _r = (vectorUp _o) apply { round (_x * 1000) };
        deleteVehicle _o;
        _r
    }], [0, 0, 1000]],
    ["assertEqual", ["modelToWorld / worldToModel with heading north", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        private _r = [_o modelToWorld [1, 2, 3], _o worldToModel [101, 202, 3], _o modelToWorldVisual [0, 10, 0], _o worldToModelVisual [100, 210, 0]];
        deleteVehicle _o;
        _r
    }], [[101, 202, 3], [1, 2, 3], [100, 210, 0], [0, 10, 0]]],
    ["assertEqual", ["modelToWorld rotates with the heading", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        _o setDir 90;
        private _r = [
            (_o modelToWorld [0, 10, 0]) apply { round (_x * 1000) },
            (_o modelToWorld [1, 0, 0]) apply { round (_x * 1000) },
            (_o worldToModel (_o modelToWorld [1, 2, 3])) apply { round (_x * 1000) }
        ];
        deleteVehicle _o;
        _r
    }], [[110000, 200000, 0], [100000, 199000, 0], [1000, 2000, 3000]]],
    ["assertEqual", ["modelToWorldWorld / modelToWorldVisualWorld are ASL variants", {
        private _o = "Box_F" createVehicle [100, 200, 5];
        private _r = [_o modelToWorldWorld [0, 1, 0], _o modelToWorldVisualWorld [0, 0, 1]];
        deleteVehicle _o;
        _r
    }], [[100, 201, 5], [100, 200, 6]]],
    ["assertEqual", ["vectorModelToWorld / vectorWorldToModel ignore the position", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        _o setDir 90;
        private _r = [
            (_o vectorModelToWorld [0, 1, 0]) apply { round (_x * 1000) },
            (_o vectorModelToWorldVisual [1, 0, 0]) apply { round (_x * 1000) },
            (_o vectorWorldToModel [1, 0, 0]) apply { round (_x * 1000) },
            (_o vectorWorldToModelVisual [0, 0, 2]) apply { round (_x * 1000) }
        ];
        deleteVehicle _o;
        _r
    }], [[1000, 0, 0], [0, -1000, 0], [0, 1000, 0], [0, 0, 2000]]],
    ["assertEqual", ["velocityModelSpace / setVelocityModelSpace / speed", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        _o setDir 90;
        _o setVelocity [10, 0, 0];
        private _ms = (velocityModelSpace _o) apply { round (_x * 1000) };
        private _speed = round speed _o;
        _o setVelocityModelSpace [0, 5, 0];
        private _r = [_ms, _speed, (velocity _o) apply { round (_x * 1000) }];
        deleteVehicle _o;
        _r
    }], [[0, 10000, 0], 36, [5000, 0, 0]]],
    ["assertEqual", ["speed is negative when moving backwards", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        _o setVelocity [0, -2, 0];
        private _r = round speed _o;
        deleteVehicle _o;
        _r
    }], -7],
    ["assertEqual", ["getPosASL / getPosWorld / visual variants equal the position", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        _o setPosATL [1, 2, 3];
        private _r = [getPosASL _o, getPosWorld _o, getPosWorldVisual _o, getPosASLVisual _o, getPosATLVisual _o, getPosVisual _o, visiblePosition _o, visiblePositionASL _o, getPosASLW _o];
        deleteVehicle _o;
        _r
    }], [[1, 2, 3], [1, 2, 3], [1, 2, 3], [1, 2, 3], [1, 2, 3], [1, 2, 3], [1, 2, 3], [1, 2, 3], [1, 2, 3]]],
    ["assertEqual", ["position getters on objNull return [0,0,0]", {
        [getPosASL objNull, getPosWorld objNull, getPosWorldVisual objNull, vectorDir objNull, vectorUp objNull]
    }], [[0, 0, 0], [0, 0, 0], [0, 0, 0], [0, 0, 0], [0, 0, 0]]],
    ["assertEqual", ["setPosASL / setPosASLW / setPosWorld move the object", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        _o setPosASL [5, 6, 7];
        private _a = getPosATL _o;
        _o setPosASLW [8, 9, 10];
        private _b = getPos _o;
        _o setPosWorld [1, 2, 0];
        private _r = [_a, _b, getPosWorld _o];
        deleteVehicle _o;
        _r
    }], [[5, 6, 7], [8, 9, 10], [1, 2, 0]]],
    ["assertEqual", ["position conversions are the identity on a flat world", {
        [ASLToAGL [1, 2, 3], AGLToASL [1, 2, 3], ASLToATL [4, 5, 6], ATLToASL [4, 5, 6]]
    }], [[1, 2, 3], [1, 2, 3], [4, 5, 6], [4, 5, 6]]],
    ["assertEqual", ["binary getPos from a position", {
        ([10, 20, 5] getPos [10, 90]) apply { round (_x * 1000) }
    }], [20000, 20000, 0]],
    ["assertEqual", ["binary getPos from an object", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        private _r = (_o getPos [10, 180]) apply { round (_x * 1000) };
        deleteVehicle _o;
        _r
    }], [100000, 190000, 0]],
    ["assertEqual", ["getRelPos is relative to the object's heading", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        _o setDir 90;
        private _r = [(_o getRelPos [10, 0]) apply { round (_x * 1000) }, (_o getRelPos [10, 90]) apply { round (_x * 1000) }];
        deleteVehicle _o;
        _r
    }], [[110000, 200000, 0], [100000, 190000, 0]]],
    ["assertEqual", ["getRelDir to positions and objects", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        private _t = "Box_F" createVehicle [110, 200, 0];
        _o setDir 90;
        private _r = [round (_o getRelDir [100, 210, 0]), round (_o getRelDir _t), round (_o getRelDir [90, 200, 0])];
        deleteVehicle _o;
        deleteVehicle _t;
        _r
    }], [270, 0, 180]],
    ["assertEqual", ["eyePos / aimPos / eyeDirection", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        _o setDir 90;
        private _r = [eyePos _o, aimPos _o, (eyeDirection _o) apply { round (_x * 1000) }, (getCameraViewDirection _o) apply { round (_x * 1000) }];
        deleteVehicle _o;
        _r
    }], [[100, 200, 1], [100, 200, 1], [1000, 0, 0], [1000, 0, 0]]],
    ["assertEqual", ["eyePos of a unit is at head height", {
        private _u = createAgent ["B_Soldier_F", [50, 60, 0], [], 0, "NONE"];
        private _r = [eyePos _u, aimPos _u];
        deleteVehicle _u;
        _r
    }], [[50, 60, 1.6], [50, 60, 0.9]]],
    ["assertEqual", ["positionCameraToWorld uses the player's eye", {
        private _p = getPosATL player;
        private _d = getDir player;
        player setPosATL [10, 20, 0];
        player setDir 0;
        private _r = (positionCameraToWorld [1, 0, 10]) apply { round (_x * 1000) };
        player setPosATL _p;
        player setDir _d;
        _r
    }], [11000, 30000, 1600]],
    ["assertEqual", ["isTouchingGround", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        private _a = isTouchingGround _o;
        _o setPosATL [100, 200, 50];
        private _r = [_a, isTouchingGround _o, isTouchingGround objNull];
        deleteVehicle _o;
        _r
    }], [true, false, false]],
    ["assertEqual", ["getCenterOfMass / selectionPosition are the model origin", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        private _r = [getCenterOfMass _o, _o selectionPosition "head", _o selectionPosition ["head", "HitPoints"]];
        deleteVehicle _o;
        _r
    }], [[0, 0, 0], [0, 0, 0], [0, 0, 0]]],
    ["assertEqual", ["boundingBox / boundingBoxReal approximations", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        private _bb = boundingBox _o;
        private _r = [
            _bb select [0, 2],
            round ((_bb select 2) * 1000),
            (0 boundingBoxReal _o) select [0, 2],
            round (((0 boundingBoxReal _o) select 2) * 1000)
        ];
        deleteVehicle _o;
        _r
    }], [[[-2.5, -4, 0], [2.5, 4, 2]], 9644, [[-2.5, -4, 0], [2.5, 4, 2]], 9644]],
    ["assertEqual", ["sizeOf an unknown class is 0", {
        sizeOf "SomeClassThatDoesNotExist"
    }], 0],
    ["assertEqual", ["terrain queries on the flat world", {
        [getTerrainHeightASL [1, 2], getTerrainHeight [1, 2], surfaceNormal [1, 2], surfaceIsWater [1, 2], surfaceIsWater [1, 2, 3]]
    }], [0, 0, [0, 0, 1], false, false]],
    ["assertEqual", ["there are no roads, buildings or terrain objects", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        private _r = [isOnRoad [1, 2], isOnRoad _o, roadsConnectedTo _o, isNull roadAt _o, isNull nearestBuilding _o, nearestTerrainObjects [[0, 0, 0], [], 100]];
        deleteVehicle _o;
        _r
    }], [false, false, [], true, true, []]],
    ["assertEqual", ["buildingPos", {
        private _o = "Box_F" createVehicle [100, 200, 0];
        private _r = [_o buildingPos -1, _o buildingPos 0];
        deleteVehicle _o;
        _r
    }], [[], [0, 0, 0]]],
    ["assertEqual", ["lineIntersectsSurfaces hits the ground plane", {
        [
            lineIntersectsSurfaces [[0, 0, 10], [0, 0, -10]],
            lineIntersectsSurfaces [[0, 0, 10], [10, 0, 10]]
        ]
    }], [[[[0, 0, 0], [0, 0, 1], objNull, objNull]], []]],
    ["assertEqual", ["terrainIntersect / terrainIntersectASL / terrainIntersectAtASL", {
        [
            terrainIntersect [[0, 0, 1], [0, 0, -1]],
            terrainIntersectASL [[0, 0, 1], [10, 0, 1]],
            terrainIntersectAtASL [[0, 0, 10], [10, 0, -10]],
            terrainIntersectAtASL [[0, 0, 10], [10, 0, 10]]
        ]
    }], [true, false, [5, 0, 0], [0, 0, 0]]],
    ["assertEqual", ["object intersection queries find nothing", {
        [
            lineIntersects [[0, 0, 1], [10, 0, 1]],
            lineIntersectsObjs [[0, 0, 1], [10, 0, 1], objNull, objNull, false, 32],
            lineIntersectsWith [[0, 0, 1], [10, 0, 1]],
            [objNull, "FIRE"] intersect [[0, 0, 1], [10, 0, 1]]
        ]
    }], [false, [], [], []]],
    ["assertEqual", ["checkVisibility is blocked only by the ground", {
        [
            [objNull, "VIEW"] checkVisibility [[0, 0, 2], [10, 0, 2]],
            [objNull, "VIEW"] checkVisibility [[0, 0, 2], [10, 0, -2]]
        ]
    }], [1, 0]],
    ["assertEqual", ["mapGridPosition", {
        private _o = "Box_F" createVehicle [50, 60, 0];
        private _r = [mapGridPosition [1234, 5678], mapGridPosition _o, mapGridPosition [-5, -5]];
        deleteVehicle _o;
        _r
    }], ["012056", "000000", "000000"]],
    ["assertEqual", ["inArea with optional fields, object centre and height", {
        private _o = "Box_F" createVehicle [10, 10, 0];
        private _r = [
            [12, 10] inArea [_o, 3, 1],
            [10, 12] inArea [_o, 3, 1],
            [10, 12.5] inArea [_o, 3, 1, 90, true],
            [10, 14] inArea [_o, 3, 1, 90, true],
            _o inArea [[10, 10, 50], 5, 5, 0, false, -1],
            _o inArea [[10, 10, 50], 5, 5, 0, false, 10],
            _o inArea [[10, 10, 5], 5, 5, 0, false, 10],
            [0, 0] inArea [objNull, 1, 1]
        ];
        deleteVehicle _o;
        _r
    }], [true, false, true, false, true, false, true, false]],
    ["assertEqual", ["inPolygon", {
        private _poly = [[0, 0], [10, 0], [10, 10], [0, 10]];
        [[5, 5] inPolygon _poly, [15, 5] inPolygon _poly, [5, 5, 100] inPolygon _poly, [1, 1] inPolygon []]
    }], [true, false, true, false]]
]
