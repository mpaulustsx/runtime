// loadFile: the raw content (no preprocessing) of a file, resolved like
// preprocessFile resolves it. A missing file or a directory is a warning
// and "". The data file sits next to this test (it is no .sqf, so it is not
// run as a test). Carriage returns are dropped before comparing, in case
// git checked the file out with CRLF line endings.
loadfile_fnc_lf = { (_this splitString toString [13]) joinString "" };
loadfile_expected = [
    "// loadFile returns this file as it is:",
    "#define LOADFILE_MACRO 42",
    "LOADFILE_MACRO",
    "/* ""quoted"" text */ __FILE__",
    ""
] joinString toString [10];
[
    ["assertEqual", ["the content as it is, not preprocessed", {
        (loadFile "sqf\file_loadfile_data.txt") call loadfile_fnc_lf
    }], loadfile_expected],
    ["assertEqual", ["root-relative, forward slashes and any case resolve the same file", {
        [
            loadFile "\sqf\file_loadfile_data.txt",
            loadFile "sqf/file_loadfile_data.txt",
            loadFile "SQF\File_LoadFile_Data.TXT"
        ] apply { _x call loadfile_fnc_lf }
    }], [loadfile_expected, loadfile_expected, loadfile_expected]],
    ["assertEqual", ["preprocessFile of the same file differs", {
        ((preprocessFile "sqf\file_loadfile_data.txt") call loadfile_fnc_lf) isEqualTo loadfile_expected
    }], false],
    ["assertEqual", ["a missing file, a directory and an empty path give an empty string", {
        [loadFile "sqf\file_loadfile_missing.txt", loadFile "sqf", loadFile "\sqf\", loadFile ""]
    }], ["", "", "", ""]]
]
