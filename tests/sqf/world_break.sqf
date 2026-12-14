// break leaves the innermost loop; `for [{init}, {condition}, {step}] do`.
// break outside of any loop is covered by the cli.break.outside_loop test:
// every test here already runs inside the framework's own forEach loop.
[
    // ---- break in every loop form
    ["assertEqual", ["break leaves forEach", {
        private _r = [];
        { if (_x == 2) then { break }; _r pushBack _x } forEach [1, 2, 3];
        _r
    }], [1]],
    ["assertEqual", ["break directly in the loop body", {
        private _r = [];
        { _r pushBack _x; break; _r pushBack -1 } forEach [1, 2];
        _r
    }], [1]],
    ["assertEqual", ["break leaves forEachReversed", {
        private _r = [];
        { if (_x == 1) then { break }; _r pushBack _x } forEachReversed [1, 2, 3];
        _r
    }], [3, 2]],
    ["assertEqual", ["break leaves for from/to", {
        private _r = [];
        for "_i" from 0 to 3 do { if (_i == 2) then { break }; _r pushBack _i };
        _r
    }], [0, 1]],
    ["assertEqual", ["break leaves for from/to/step", {
        private _r = [];
        for "_i" from 10 to 0 step -2 do { if (_i < 5) then { break }; _r pushBack _i };
        _r
    }], [10, 8, 6]],
    ["assertEqual", ["break leaves the for array form without running step", {
        private _r = [];
        private _steps = 0;
        for [{ private _i = 0 }, { _i < 10 }, { _i = _i + 1; _steps = _steps + 1 }] do {
            if (_i == 3) then { break };
            _r pushBack _i;
        };
        [_r, _steps]
    }], [[0, 1, 2], 3]],
    ["assertEqual", ["break leaves while (BIKI example 3)", {
        private _r = [];
        private _value = 0;
        while { _value < 10 } do {
            if (_value == 8) then { break };
            _r pushBack _value;
            _value = _value + 1;
        };
        _r
    }], [0, 1, 2, 3, 4, 5, 6, 7]],
    ["assertEqual", ["break ends while {true}", {
        private _n = 0;
        while { true } do { _n = _n + 1; if (_n >= 5) then { break } };
        _n
    }], 5],
    ["assertEqual", ["break in count returns the matches so far", {
        { if (_x == 3) then { break }; _x > 1 } count [1, 2, 3, 4]
    }], 1],
    ["assertEqual", ["break in select returns the elements selected so far", {
        [1, 2, 3, 4] select { if (_x == 3) then { break }; true }
    }], [1, 2]],
    ["assertEqual", ["break in apply returns the results so far", {
        [1, 2, 3] apply { if (_x == 3) then { break }; _x * 10 }
    }], [10, 20]],
    ["assertEqual", ["break in findIf finds nothing", {
        [1, 2, 3] findIf { if (_x == 2) then { break }; false }
    }], -1],
    ["assertEqual", ["findIf still finds an element before a break", {
        [1, 2, 3] findIf { if (_x == 3) then { break }; _x == 2 }
    }], 1],
    ["assertEqual", ["BIKI example 2: break once found", {
        private _holder = -1;
        { if (_x == "b") then { _holder = _forEachIndex; break } } forEach ["a", "b", "c", "b"];
        _holder
    }], 1],
    // ---- where break may be called from
    ["assertEqual", ["break from a switch case inside a loop", {
        private _r = [];
        {
            switch (_x) do {
                case 2: { break };
                default { _r pushBack _x };
            };
            _r pushBack "end";
        } forEach [1, 2, 3];
        _r
    }], [1, "end"]],
    ["assertEqual", ["break from called code inside a loop", {
        private _r = [];
        { [] call { if (_x == 2) then { break } }; _r pushBack _x } forEach [1, 2, 3];
        _r
    }], [1]],
    ["assertEqual", ["break from nested ifs", {
        private _r = [];
        for "_i" from 1 to 5 do { if (_i > 1) then { if (_i == 3) then { break } }; _r pushBack _i };
        _r
    }], [1, 2]],
    // ---- nested loops: only the innermost loop is left
    ["assertEqual", ["break only leaves the innermost forEach", {
        private _r = [];
        {
            private _outer = _x;
            { if (_x == 2) then { break }; _r pushBack (_outer * 10 + _x) } forEach [1, 2, 3];
            _r pushBack _outer;
        } forEach [1, 2];
        _r
    }], [11, 1, 21, 2]],
    ["assertEqual", ["break in a for inside a while", {
        private _r = [];
        private _n = 0;
        while { _n < 2 } do {
            _n = _n + 1;
            for "_i" from 1 to 5 do { if (_i == 3) then { break }; _r pushBack [_n, _i] };
        };
        _r
    }], [[1, 1], [1, 2], [2, 1], [2, 2]]],
    ["assertEqual", ["break in the outer loop after an inner loop finished", {
        private _r = [];
        {
            { _r pushBack _x } forEach [7, 8];
            if (_x == 1) then { break };
            _r pushBack _x;
        } forEach [0, 1, 2];
        _r
    }], [7, 8, 0, 7, 8]],
    ["assertEqual", ["break in a loop of called code leaves the caller's loop running", {
        private _r = [];
        {
            [] call { { if (_x == 2) then { break }; _r pushBack _x } forEach [1, 2, 3] };
            _r pushBack "o";
        } forEach [0, 1];
        _r
    }], [1, "o", 1, "o"]],
    ["assertEqual", ["break in count nested in apply", {
        [[1, 2, 3], [4, 5]] apply { { if (_x == 2) then { break }; true } count _x }
    }], [1, 2]],
    // ---- the loop's result and the value stack after a break
    ["assertTrue", ["a broken forEach returns nil", { isNil { { break } forEach [1, 2] } }]],
    ["assertTrue", ["a broken while returns nil", { isNil { while { true } do { break } } }]],
    ["assertEqual", ["values pushed before the loop survive a break", {
        private _a = [1, ({ if (_x == 2) then { break } } forEach [1, 2, 3]), ({ break } count [5]), 3];
        [count _a, _a # 0, isNil { _a # 1 }, _a # 2, _a # 3]
    }], [4, 1, true, 0, 3]],
    ["assertEqual", ["code after the loop runs", {
        private _r = [];
        { break } forEach [1];
        _r pushBack "after";
        for "_i" from 0 to 1 do { break };
        _r pushBack "after for";
        _r
    }], ["after", "after for"]],
    ["assertEqual", ["variables of the scope around the loop keep their values", {
        private _a = 1;
        { _a = _a + 1; if (_a == 3) then { break } } forEach [0, 0, 0, 0];
        _a
    }], 3],
    // ---- for [{init}, {condition}, {step}] do {code}
    ["assertEqual", ["for array form counts", {
        private _r = [];
        for [{ private _i = 0 }, { _i < 3 }, { _i = _i + 1 }] do { _r pushBack _i };
        _r
    }], [0, 1, 2]],
    ["assertEqual", ["for array form returns the last code result", {
        for [{ private _i = 0 }, { _i < 3 }, { _i = _i + 1 }] do { _i * 2 }
    }], 4],
    ["assertTrue", ["for array form with a false condition never runs the code", {
        private _ran = false;
        private _nil = isNil { for [{ private _i = 5 }, { _i < 3 }, { _i = _i + 1 }] do { _ran = true; 1 } };
        !_ran && _nil
    }]],
    ["assertTrue", ["for array form init variables stay inside the loop", {
        for [{ private _i = 0 }, { _i < 2 }, { _i = _i + 1 }] do {};
        isNil "_i"
    }]],
    ["assertEqual", ["for array form updates outer variables", {
        private _sum = 0;
        for [{ private _i = 1 }, { _i <= 4 }, { _i = _i + 1 }] do { _sum = _sum + _i };
        _sum
    }], 10],
    ["assertEqual", ["for array form code variables are fresh every iteration", {
        private _fresh = 0;
        for [{ private _i = 0 }, { _i < 3 }, { _i = _i + 1 }] do {
            if (isNil "_seen") then { _fresh = _fresh + 1 };
            private _seen = true;
        };
        _fresh
    }], 3],
    ["assertEqual", ["for array form with an outer loop variable (Vindicta fn_numberToStringZeroPad)", {
        private _str = "7";
        private _padding = 3;
        private _length = count _str;
        for [{ private _i = 0 }, { _i < _padding - _length }, { _i = _i + 1 }] do { _str = "0" + _str };
        _str
    }], "007"],
    ["assertEqual", ["continue in the for array form still runs step", {
        private _r = [];
        for [{ private _i = 0 }, { _i < 5 }, { _i = _i + 1 }] do { if (_i % 2 == 0) then { continue }; _r pushBack _i };
        _r
    }], [1, 3]],
    ["assertEqual", ["nested for array forms", {
        private _r = [];
        for [{ private _i = 0 }, { _i < 2 }, { _i = _i + 1 }] do {
            for [{ private _j = 0 }, { _j < 2 }, { _j = _j + 1 }] do { _r pushBack [_i, _j] };
        };
        _r
    }], [[0, 0], [0, 1], [1, 0], [1, 1]]],
    ["assertException", ["for array form needs three code blocks", { for [{ true }, { false }] do {} }]]
]
