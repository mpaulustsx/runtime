// A script error inside a UI event handler is reported with a stack trace
// and ends that handler only; the script that fired the event carries on.
diag_log "before";
private _c = (findDisplay 46) ctrlCreate ["RscButton", 5];
_c ctrlAddEventHandler ["ButtonClick", { diag_log "handler"; private _value = [1, 2] select 5; diag_log "never reached"; }];
ctrlActivate _c;
diag_log "after";
