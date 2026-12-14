[
    ["assertEqual", ["continue skips a forEach iteration", {
        private _r = [];
        { if (_x == 2) then { continue }; _r pushBack [_x, _forEachIndex]; } forEach [1, 2, 3];
        _r
    }], [[1, 0], [3, 2]]],
    ["assertEqual", ["continue skips a for iteration", {
        private _r = [];
        for "_i" from 0 to 5 do { if (_i % 2 == 0) then { continue }; _r pushBack _i; };
        _r
    }], [1, 3, 5]],
    ["assertEqual", ["continue skips a while iteration and re-checks the condition", {
        private _r = [];
        private _n = 0;
        while { _n < 5 } do { _n = _n + 1; if (_n == 3) then { continue }; _r pushBack _n; };
        _r
    }], [1, 2, 4, 5]],
    ["assertEqual", ["continue directly in the loop body", {
        private _r = [];
        { _r pushBack _x; continue; _r pushBack -1; } forEach [1, 2];
        _r
    }], [1, 2]],
    ["assertEqual", ["continue from a switch case inside a loop", {
        private _r = [];
        {
            switch (_x) do {
                case 2: { continue };
                default { _r pushBack _x };
            };
            _r pushBack "end";
        } forEach [1, 2, 3];
        _r
    }], [1, "end", 3, "end"]],
    ["assertEqual", ["continue from called code inside a loop", {
        private _r = [];
        { [] call { if (_x == 1) then { continue } }; _r pushBack _x } forEach [1, 2];
        _r
    }], [2]],
    ["assertEqual", ["continue only affects the innermost loop", {
        private _r = [];
        {
            private _outer = _x;
            { if (_x == 2) then { continue }; _r pushBack (_outer * 10 + _x) } forEach [1, 2, 3];
        } forEach [1, 2];
        _r
    }], [11, 13, 21, 23]],
    ["assertEqual", ["continue counts as false in count", { { if (_x > 2) then { continue }; true } count [1, 2, 3, 4] }], 2],
    ["assertEqual", ["continue counts as false in select", { [1, 2, 3, 4] select { if (_x == 2) then { continue }; true } }], [1, 3, 4]],
    ["assertEqual", ["continue counts as false in findIf", { [1, 2, 3] findIf { if (_x < 3) then { continue }; true } }], 2],
    ["assertEqual", ["continueWith gives the iteration result in apply", { [1, 2, 3] apply { if (_x == 2) then { continueWith 20 }; _x } }], [1, 20, 3]],
    ["assertEqual", ["continueWith gives the condition in select", { [1, 2, 3] select { continueWith (_x != 2); false } }], [1, 3]],
    ["assertEqual", ["breakTo continues in the named scope", {
        private _f = {
            scopeName "s0";
            private _ret = 0;
            for "_i" from 0 to 10 do { if (_i == 3) then { _ret = _i; breakTo "s0"; }; };
            _ret + 100
        };
        call _f
    }], 103],
    ["assertEqual", ["breakTo out of a switch", {
        private _r = [];
        scopeName "switch";
        switch (1) do { case 1: { _r pushBack 1; if (true) then { breakTo "switch" }; _r pushBack 2 }; };
        _r pushBack 3;
        _r
    }], [1, 3]],
    ["assertEqual", ["breakTo a scope named inside a loop body", {
        private _r = [];
        {
            scopeName "data";
            { if (_x == 2) then { breakTo "data" }; _r pushBack _x } forEach [1, 2, 3];
            _r pushBack "x";
        } forEach [0, 1];
        _r
    }], [1, "x", 1, "x"]],
    ["assertEqual", ["scopeName may repeat the same name in every loop iteration", {
        private _n = 0;
        for "_i" from 1 to 3 do { scopeName "body"; _n = _n + _i };
        _n
    }], 6],
    ["assertException", ["breakTo an unknown scope errors", { breakTo "no-such-scope-anywhere" }]]
]
