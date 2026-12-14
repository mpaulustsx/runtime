// Undefines the -D CC_REQUIRED macro. Must not affect the files checked
// after this one (needs_define.sqf still sees it).
#undef CC_REQUIRED
diag_log "undefined";
