// Arma resolves file names case-insensitively. A lookup with different
// casing than the file on disk must still find it on case-sensitive systems.
[
    ["assertEqual", { call compile preprocessFileLineNumbers "lookup-data\caseinsensitive_target.sqf" }, "case-insensitive-ok"],
    ["assertEqual", { call compile preprocessFileLineNumbers "LOOKUP-DATA\CASEINSENSITIVE_TARGET.SQF" }, "case-insensitive-ok"],
    ["assertEqual", { call compile preprocessFileLineNumbers "Lookup-Data\caseInsensitive_target.SQF" }, "case-insensitive-ok"]
]
