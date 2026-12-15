// lockWP with targets it cannot use: a warning each, then the script
// carries on.
objNull lockWP true;
private _agent = createAgent ["C_man_1", [0, 0, 0], [], 0, "NONE"];
_agent lockWP true;
diag_log "invalid forms done";
