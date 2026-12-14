// The runtime error is logged (and recovered by try), then the script sets
// an explicit exit code, which must win over --fail-on-error.
try { private _value = [1] select 5; } catch {};
exitcode__ 3;
