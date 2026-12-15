// getVariable/setVariable on a group read the group from the right operand
// (the name or the [name, value] array), cast it to a group and killed the
// VM with SIGSEGV.
private _g = createGroup west;
_g setVariable ["a", 5];
_g setVariable ["b", "x", true];
diag_log ["group variables", _g getVariable "a", _g getVariable ["b", 1], _g getVariable ["c", 2], isNil { _g getVariable "c" }];
