[
    ["assertEqual", ["unary + on an array deep-copies nested hashmaps", {
        private _hm = createHashMapFromArray [["a", 1], ["arr", [10]]];
        private _orig = [_hm];
        private _copy = +_orig;
        (_copy select 0) set ["a", 99];
        ((_copy select 0) get "arr") pushBack 20;
        [
            !((_copy select 0) isEqualRef _hm),
            _hm get "a",
            (_copy select 0) get "a",
            _hm get "arr",
            (_copy select 0) get "arr"
        ]
    }], [true, 1, 99, [10], [10, 20]]],

    ["assertEqual", ["unary + on deeply nested arrays and hashmaps isolates every level", {
        private _leaf = createHashMapFromArray [["x", 5]];
        private _outer = createHashMapFromArray [["nested", [_leaf]]];
        private _copyArr = +[[_outer]];
        private _copyLeaf = (((_copyArr select 0) select 0) get "nested") select 0;
        _copyLeaf set ["x", 42];
        [!(_copyLeaf isEqualRef _leaf), _leaf get "x", _copyLeaf get "x"]
    }], [true, 5, 42]],

    ["assertEqual", ["unary + on a hashmap deep-copies nested hashmaps as well as arrays", {
        private _inner = createHashMapFromArray [["k", "orig"]];
        private _outer = createHashMapFromArray [["child", _inner]];
        private _copy = +_outer;
        (_copy get "child") set ["k", "mutated"];
        [!((_copy get "child") isEqualRef _inner), _inner get "k", (_copy get "child") get "k"]
    }], [true, "orig", "mutated"]],

    ["assertTrue", ["unary + on a cyclic hashmap inside an array terminates safely", {
        private _hm = createHashMapFromArray [["id", 1]];
        _hm set ["self", _hm];
        private _copy = +[_hm];
        !((_copy select 0) isEqualRef _hm) && { ((_copy select 0) get "id") == 1 }
    }]]
]
