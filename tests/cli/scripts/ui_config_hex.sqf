// A malformed hex constant leaves the property at its default instead of
// aborting the VM; well-formed ones still evaluate.
diag_log "before";
private _empty = (findDisplay 46) ctrlCreate ["ui_test_HexEmpty", 1];
diag_log ["empty", ctrlPosition _empty];
private _long = (findDisplay 46) ctrlCreate ["ui_test_HexLong", 2];
diag_log ["long", (ctrlPosition _long select 2) > 1e25];
diag_log "after";
