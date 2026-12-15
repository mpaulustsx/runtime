// Dates, parseSimpleArray, weighted/seeded random, compileFinal and the
// world/config nulars.
[
    ["assertEqual", ["date starts at a fixed mission date", {
        [date, dayTime]
    }], [[2024, 1, 1, 12, 0], 12]],
    ["assertEqual", ["setDate changes date and dayTime", {
        setDate [2035, 7, 6, 14, 30];
        [date, dayTime]
    }], [[2035, 7, 6, 14, 30], 14.5]],
    ["assertEqual", ["setDate carries out of range hours and minutes", {
        setDate [2035, 12, 31, 23, 90];
        date
    }], [2036, 1, 1, 0, 30]],
    ["assertEqual", ["setDate carries out of range months and days", {
        private _r = [];
        { setDate _x; _r pushBack date } forEach [
            [2035, 1, 32, 12, 0],
            [2035, 2, 30, 12, 0],
            [2024, 13, 1, 12, 0],
            [2035, 3, 0, 12, 0],
            [2035, 0, 15, 12, 0],
            [2035, 25, 1, 12, 0]
        ];
        _r
    }], [[2035, 2, 1, 12, 0], [2035, 3, 2, 12, 0], [2025, 1, 1, 12, 0], [2035, 2, 28, 12, 0], [2034, 12, 15, 12, 0], [2037, 1, 1, 12, 0]]],
    ["assertEqual", ["setDate has no December 31st in a leap year", {
        private _r = [];
        { setDate _x; _r pushBack date } forEach [
            [1980, 12, 31, 12, 0],
            [1980, 12, 30, 12, 0],
            [1980, 2, 29, 12, 0],
            [1981, 12, 31, 12, 0]
        ];
        _r
    }], [[1981, 1, 1, 12, 0], [1980, 12, 30, 12, 0], [1980, 2, 29, 12, 0], [1981, 12, 31, 12, 0]]],
    ["assertEqual", ["dateToNumber carries out of range months and days", {
        [
            round ((dateToNumber [2035, 1, 32, 0, 0]) * 365),
            round ((dateToNumber [2035, 13, 1, 0, 0]) * 365),
            round ((dateToNumber [2035, 0, 1, 0, 0]) * 365)
        ]
    }], [31, 365, -31]],
    ["assertEqual", ["dateToNumber of known dates", {
        [
            round ((dateToNumber [2035, 7, 6, 12, 0]) * 1000000),
            dateToNumber [2035, 1, 1, 0, 0],
            round ((dateToNumber [2035, 1, 2, 0, 0]) * 365),
            round ((dateToNumber [2035, 12, 31, 23, 59]) * 100000),
            round ((dateToNumber [2008, 12, 31, 23, 59]) * 100000)
        ]
    }], [510959, 0, 1, 100000, 100274]],
    ["assertEqual", ["dateToNumber counts February 29th in leap years", {
        [
            round ((dateToNumber [2008, 3, 1, 0, 0]) * 365),
            round ((dateToNumber [2007, 3, 1, 0, 0]) * 365),
            round ((dateToNumber [2000, 3, 1, 0, 0]) * 365),
            round ((dateToNumber [1900, 3, 1, 0, 0]) * 365)
        ]
    }], [60, 59, 60, 59]],
    ["assertEqual", ["numberToDate wiki example", {
        numberToDate [2008, 0.5324]
    }], [2008, 7, 13, 7, 49]],
    ["assertEqual", ["numberToDate inverts dateToNumber", {
        [
            numberToDate [2035, dateToNumber [2035, 7, 6, 12, 0]],
            numberToDate [2008, dateToNumber [2008, 2, 29, 23, 59]],
            numberToDate [2035, 0]
        ]
    }], [[2035, 7, 6, 12, 0], [2008, 2, 29, 23, 59], [2035, 1, 1, 0, 0]]],
    ["assertEqual", ["numberToDate carries into other years", {
        [numberToDate [2035, 1.5], numberToDate [2035, -0.25], numberToDate [2035, 1]]
    }], [[2036, 7, 1, 12, 0], [2034, 10, 1, 18, 0], [2036, 1, 1, 0, 0]]],
    ["assertEqual", ["numberToDate of a date difference", {
        private _diff = (dateToNumber [2035, 7, 8, 18, 0]) - (dateToNumber [2035, 7, 6, 12, 0]);
        numberToDate [0, _diff]
    }], [0, 1, 3, 6, 0]],
    ["assertEqual", ["parseSimpleArray of numbers, strings, booleans and nested arrays", {
        parseSimpleArray "[1,""2"",true,[4,""five"",false]]"
    }], [1, "2", true, [4, "five", false]]],
    ["assertEqual", ["parseSimpleArray tolerates whitespace, single quotes and keyword case", {
        parseSimpleArray "  [ 'it''s' , TRUE , False , -1.5e2 , .5 , [ ] ]  "
    }], ["it's", true, false, -150, 0.5, []]],
    ["assertEqual", ["parseSimpleArray escapes doubled quotes", {
        parseSimpleArray "[""say """"hi"""""", 'a""b']"
    }], ["say ""hi""", "a""b"]],
    ["assertEqual", ["parseSimpleArray reads nil keywords as nil", {
        private _arr = parseSimpleArray "[nil, null, <null>, any, 1]";
        [count _arr, isNil { _arr select 0 }, isNil { _arr select 1 }, isNil { _arr select 2 }, isNil { _arr select 3 }, _arr select 4]
    }], [5, true, true, true, true, 1]],
    ["assertEqual", ["parseSimpleArray round trips str", {
        private _arr = [1, -2.5, "x", [true, ["y"]], []];
        parseSimpleArray str _arr isEqualTo _arr
    }], true],
    ["assertEqual", ["parseSimpleArray of invalid input is []", {
        [parseSimpleArray "[1,2", parseSimpleArray "5", parseSimpleArray "[foo]", parseSimpleArray "[1,]", parseSimpleArray "[1] 2", parseSimpleArray ""]
    }], [[], [], [], [], [], []]],
    ["assertEqual", ["selectRandomWeighted never picks zero weights", {
        [
            selectRandomWeighted ["a", 0, "b", 1, "c", 0],
            ["a", "b", "c"] selectRandomWeighted [0, 0, 3],
            ["a", "b", "c"] selectRandomWeighted [0, -1, 2],
            ["a", "b"] selectRandomWeighted [0, 5, 7]
        ]
    }], ["b", "c", "c", "b"]],
    ["assertEqual", ["selectRandomWeighted is nil without a positive weight", {
        [
            isNil { selectRandomWeighted [] },
            isNil { selectRandomWeighted ["a", 0, "b", 0] },
            isNil { [] selectRandomWeighted [] },
            isNil { ["a"] selectRandomWeighted [0] }
        ]
    }], [true, true, true, true]],
    ["assertEqual", ["selectRandomWeighted follows the weights", {
        private _b = 0;
        for "_i" from 1 to 2000 do {
            if ((selectRandomWeighted ["a", 1, "b", 3]) == "b") then { _b = _b + 1 };
        };
        _b > 1300 && _b < 1700
    }], true],
    ["assertEqual", ["seed random x is deterministic and within [0, x]", {
        private _a = 5 random 10;
        [
            _a == 5 random 10,
            _a >= 0 && _a <= 10,
            _a != 6 random 10,
            (0.9 random 1) == (0 random 1),
            (-0.9 random 1) == (0 random 1)
        ]
    }], [true, true, true, true, true]],
    ["assertEqual", ["seed random [x, y] is deterministic, smooth noise in [0, 1)", {
        private _a = 1 random [0.5, 0.5];
        private _values = [];
        for "_i" from 0 to 50 do { _values pushBack (3 random [_i * 0.37, _i * 0.11]); };
        [
            _a == 1 random [0.5, 0.5],
            _a != 2 random [0.5, 0.5],
            abs (_a - (1 random [0.5001, 0.5])) < 0.01,
            _values findIf { _x < 0 || _x >= 1 }
        ]
    }], [true, true, true, -1]],
    ["assertEqual", ["compileFinal compiles strings and keeps code and hashmaps", {
        private _map = createHashMapFromArray [["a", 1]];
        [call compileFinal "1 + 2", call compileFinal { 3 + 4 }, (compileFinal _map) get "a"]
    }], [3, 7, 1]],
    ["assertException", ["compileFinal of invalid code fails like compile", {
        compileFinal "1 +"
    }]],
    ["assertEqual", ["toArray returns byte values 0-255 and inverts toString", {
        [toArray "abc", toArray toString [224, 65, 255], toArray "ä"]
    }], [[97, 98, 99], [224, 65, 255], [195, 164]]],
    ["assertEqual", ["worldName is Altis", {
        [worldName, toLower worldName == "altis"]
    }], ["Altis", true]],
    ["assertEqual", ["missionConfigFile is the config root", {
        [missionConfigFile isEqualTo configFile, isClass (missionConfigFile >> "flat_tests"), getNumber (missionConfigFile >> "flat_tests" >> "A" >> "key")]
    }], [true, true, 1]],
    ["assertEqual", ["no mods modify the config", {
        [configSourceModList (configFile >> "flat_tests"), configSourceMod (configFile >> "flat_tests")]
    }], [[], ""]]
]
