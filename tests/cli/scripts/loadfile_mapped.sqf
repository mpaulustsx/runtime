// loadFile through a virtual mapping (-v <scripts>/loadfile_data|/x/vm_loadfile),
// see cli.loadfile.mapped. Missing files and directories are no errors.
private _text = loadFile "\x\vm_loadfile\data.txt";
diag_log format ["mapped: %1", (_text splitString toString [10, 13]) joinString "|"];
diag_log format ["any case: %1", (loadFile "/X/VM_LoadFile/DATA.txt") isEqualTo _text];
diag_log format ["missing: '%1' directory: '%2'", loadFile "\x\vm_loadfile\missing.txt", loadFile "\x\vm_loadfile"];
