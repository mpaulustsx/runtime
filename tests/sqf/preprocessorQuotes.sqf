// Doubled quotes are escaped quotes inside a string. The preprocessor must
// not lose track of the string state after them, otherwise every macro that
// follows in the file stays unexpanded.
#define PPQ_ADD_ONE(a) (a + 1)
private _forbidden = "\/?*:|""<>,;=";
private _single = 'it''s';
private _after = PPQ_ADD_ONE(2);
[
    ["assertEqual", { PPQ_ADD_ONE(41) }, 42],
    ["assertEqual", { count "a""b" }, 3],
    ["assertEqual", { count 'it''s' }, 4],
    ["assertEqual", { "\/?*:|""<>,;=" find """" }, 6],
    ["assertEqual", { PPQ_ADD_ONE(PPQ_ADD_ONE(1)) }, 3]
]
