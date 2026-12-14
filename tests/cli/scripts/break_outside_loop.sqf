// break outside of any loop is ignored with a warning; the script goes on.
break;
diag_log "after break";
private _f = { break; "after break in a function" };
diag_log (call _f);
