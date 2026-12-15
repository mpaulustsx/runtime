// The stack trace of a fatal error lists every frame of the script. The
// handlers queued below the failing one have not started yet (one of them
// has no instructions at all); printing them used to crash the VM.
diag_log "before";
addMissionEventHandler ["Ended", { diag_log "first handler"; private _value = [1] select 5; }];
addMissionEventHandler ["Ended", {}];
addMissionEventHandler ["Ended", { diag_log "queued handler"; }];
triggerEvent__ ["mission", "Ended", ["end1"]];
diag_log "never reached";
