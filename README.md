## SQF-VM
__SQF-VM is a fully working and open-source Virtual Machine for the scripting language of the ArmA Games.__

[![GitHub issues](https://img.shields.io/github/issues/SQFvm/vm)](https://github.com/SQFvm/vm/issues)
[![GitHub forks](https://img.shields.io/github/forks/SQFvm/vm)](https://github.com/SQFvm/vm/network)
[![GitHub license](https://img.shields.io/badge/license-LGPLv3-blue)](https://raw.githubusercontent.com/SQFvm/vm/master/LICENSE)
[![GitHub stars](https://img.shields.io/github/stars/SQFvm/vm)](https://github.com/SQFvm/vm/stargazers)
[![Github All Releases](https://img.shields.io/github/downloads/SQFvm/vm/total)](https://github.com/SQFvm/vm/releases)
[![Build Status](https://github.com/SQFvm/runtime/workflows/CI/badge.svg)](https://github.com/SQFvm/runtime/workflows/CI)
[![Discord](https://img.shields.io/discord/365800217871908864)](https://discord.gg/vpdwJtG)

### Cloning
When cloning this repository, you have to do a recursive clone by doing the following: `git clone https://github.com/SQFvm/vm.git --recursive`.

If you already have cloned without the `--recursive`, you have to perform `git submodule init` followed by `git submodule update` in order to get all dependencies cloned.

### FAQ

> ##### How to use this thing?
> To start using the SQF-VM, you just have to double click the executable.
>  
> ##### What can it be used for (examples)?
> Most obvious example is: you are using a laptop while traveling and wanna test some SQF code.
> More advanced users might even use this for unit-testing their code.
>  
> ##### Are there command line parameters available to eg. use this for unit-testing?
> Yes, there are. To get all, start the tool via command line and the parameter -?
>  
> ##### How to use the debug interface?
> There is documentation available on the github page inside of Documentation/Debugger.
>  
> ##### What is supported?
> To check what currently is supported and what is not, you can use the `help__ "name"` command.
> If it outputs proper descriptions, the command is fully supported.
> If it does not, then the command is not yet implemented sadly.
>  
> ##### I found a bug, what shall i do now?
> Try to narrow down the problem as much as you can and then head over to the github issues section to report the bug.
>  
> ##### I got a question that is not answered in here, what to do?
> Ask your question in this thread or in the discord channel and i might add it to this list :)

### Links

[Website (Download)](https://x39.io/projects?project=SQF-VM)
[Discord Invite](https://discord.gg/vpdwJtG)

### Issue / Pull Request Template

A template on how to make Pull Requests can be found [here](https://github.com/SQFvm/vm/blob/master/PULL_REQUEST_TEMPLATE.md)

For Issues please use [this](https://github.com/SQFvm/vm/blob/master/ISSUE_TEMPLATE.md) template.

### Wiki / Documentation

WIP, for now please refer to the Discord.


### CI usage / evaluating runs

Without further options the exit code only reflects inputs that failed to load, preprocess or parse, or a value set with `exitcode__`: a script that dies with a runtime error still exits `0`. These options make a run machine-checkable without scraping the console output:

| Option | Effect |
|--------|--------|
| `--fail-on-error` | Exit with `1` if any message of level error or fatal was logged (preprocessor, parser, config, runtime, uncaught `throw`) and the exit code would otherwise be `0`. A non-zero `exitcode__` value always wins and is returned unchanged. |
| `--report-json PATH` | Write a JSON report (see below) when the process ends, also after errors. |
| `--report-unimplemented` | Print `Unimplemented commands called: N distinct, M calls` and one line per called stub command (count, first location) at exit. |
| `--unimplemented-as-error` | Count every call of a stub command (`[NOT IMPLEMENTED]`) as an error instead of a warning, for `--fail-on-error` and the report. Execution is not affected. |
| `--suppress-warning CODE` | Repeatable. Drop messages with this numeric code from output, counts and report. Only warning/info/verbose/trace codes can be suppressed; an error/fatal code is ignored with a warning. |
| `--compile-check PATH` | Repeatable; a file or a directory (searched recursively for `*.sqf`, extension case-insensitive, sorted by path). Preprocesses each file with the `-v` mappings and `-D` defines, exactly as if it were compiled on its own (no macro leaks between files, `#include`s resolve like for `preprocessFileLineNumbers`), then parses it without executing anything. Prints `Compile check failed: <file>` per failure and `Compile check: <n> files, <f> failed`. Runs before any other input; if there is no other input, exits `0` if every file compiled and `1` otherwise. A failed compile check also turns an exit code of `0` of a mixed run into `1`. |
| `--compile-check-exclude GLOB` | Repeatable. Skip files whose path relative to the `--compile-check` directory (forward slashes) matches the glob: `*` (within one folder), `**` (any number of folders, `**/` also none), `?`; case-insensitive. |

Very common noise warnings and their codes: `60091` "Assigning nil to variable", `10005` "Macro defined twice", `60008` "Expected the first element of the array to be of the type ...", `60059` "Provided value is null", `60061` "No config entry with the name ... could be located", `60093` "Nil value provided for right-handed argument", `60097` stub command called (`[NOT IMPLEMENTED]`). The code of any message is listed in the JSON report.

```sh
# run a test suite, fail on any error, keep a report for the CI job
sqfvm -a --no-execute-print --fail-on-error --suppress-warning 60091 \
      -v "$PWD/src|/" -i src/Tests/RunTests.sqf --report-json sqfvm-report.json

# compile check a whole mission in one process
sqfvm -a -v "$PWD/src|/" -D _SQF_VM --compile-check src \
      --compile-check-exclude "**/tests/**" --report-json compile-report.json
```

The report (`exitCode` is the code the parent process sees; `errors`/`warnings` are capped at 2000 entries each, `counts` stay exact, and `errorsTruncated`/`warningsTruncated` are added when capped; `compileCheck` is only present with `--compile-check`):

```json
{
  "sqfvm": "2.0.0 - Dec 14 2026 12:00:00 (<git sha>)",
  "exitCode": 1,
  "counts": {"fatal": 1, "error": 1, "warning": 1, "info": 0},
  "errors": [
    {"level": "error", "code": 60009, "file": "/work/src/test.sqf", "line": 2, "column": 23, "message": "The requested index five exceeds the available range of one."},
    {"level": "fatal", "code": 60001, "file": "/work/src/test.sqf", "line": 2, "column": 23, "message": "Stacktrace: ..."}
  ],
  "warnings": [
    {"level": "warning", "code": 60097, "file": "/work/src/test.sqf", "line": 1, "column": 0, "message": "[NOT IMPLEMENTED] librarycredits"}
  ],
  "unimplemented": [
    {"command": "librarycredits", "count": 1, "file": "/work/src/test.sqf", "line": 1, "column": 0}
  ],
  "compileCheck": {"files": 2, "failed": 1, "excluded": 0, "results": [
    {"file": "/work/src/bad.sqf", "ok": false, "errors": [
      {"level": "error", "code": 30015, "file": "/work/src/bad.sqf", "line": 3, "column": 23, "message": "Parse Error: syntax error, unexpected ;, expecting ] or \",\""}
    ]},
    {"file": "/work/src/good.sqf", "ok": true, "errors": []}
  ]}
}
```

`message` is the formatted log message without the level prefix (`[ERR]`), without the `[L<line>|C<column>|<file>]` location prefix (it is in `file`/`line`/`column`) and without ANSI colors. Messages the CLI itself raises use codes `90001` (ignored `--suppress-warning`), `90002` (unreadable `--compile-check` input) and `90003` (run aborted, eg. a missing input file).

### Regenerating the Bison parsers

The generated C++ parser sources are checked in, so Bison is not required for a normal build. After changing one of the `parser.y` grammars, regenerate all parser sources with a pinned Bison 3.8.2 container:

```powershell
.\tools\regenerate-parsers.ps1
```

The script automatically uses a running Docker or Podman Linux container engine. To select one explicitly, pass `-Engine Docker` or `-Engine Podman`. This keeps Bison and its Linux build dependencies out of the Windows host installation.

For Podman on Windows, start the Podman machine first (`podman machine start`), then run:

```powershell
.\tools\regenerate-parsers.ps1 -Engine Podman
```

The image pins Bison 3.8.2 and the script regenerates the assembly, config, SQF, and SQC parsers in one disposable `--rm` container. Generated `.cc`, `.hh`, and `.output` files—including Bison's `location.hh`, `position.hh`, and `stack.hh` helpers—must not be edited by hand; make every change in `parser.y` or its tokenizer/source inputs.

Regeneration must be idempotent. Run it twice and verify that the second run leaves no parser diff:

```powershell
.\tools\regenerate-parsers.ps1 -Engine Podman -SkipBuild
git diff --exit-code -- src/parser/assembly src/parser/config src/parser/sqf src/sqc
```

### Diagnostics build flags

| Macro Name                                   | Prefix stdout                      | Description                                                                                      |
|----------------------------------------------|------------------------------------|--------------------------------------------------------------------------------------------------|
| `DF__SQF_RUNTIME__ASSEMBLY_DEBUG_ON_EXECUTE` | `\x1B[94m[ASSEMBLY ASSERT]\033[0m` | Enables enhanced debug output to console that allows diagnosing issues related to the execution. |
| `DF__SQF_FILEIO__ALL_FILES`                  | `\x1B[94m[FILEIO-ALLFILES]\033[0m` | Outputs the files located of the `allFiles ARRAY` operation.                                     |
| `DF__SQF_PREPROC__TRACE_MACRO_RESOLVE`       | `\x1B[94m[PREPROCESSOR-RS]\033[0m` | Outputs every step during resolution of macro chains.                                            |
| `DF__SQF_PREPROC__TRACE_MACRO_PARSE`         | `\x1B[94m[PP-DEFINE-PARSE]\033[0m` | Outputs additional info during macro-parsing.                                                    |
| `DF__SQF_CONFIG__REPORT_PROGRESS_BY_LINE`    | `\x1B[94m[CNF-PARSE-PROGR]\033[0m` | Counts the lines in a config-to-parse and reports progress according to it to stdout.            |
| `DF__SQF_RUNTIME__VALUE_SCOPE_DEBUG`         | `\x1B[94m[VALUE-SCOPE-DBG]\033[0m` | Every variable-change,-get,-set is logged to console.                                            |
| `DF__CLI_PRINT_INPUT_ARGS`                   | `\x1B[95m[CLI-INARG-PRINT]\033[0m` | Tells the CLI to print out the arguments received.                                               |
| `DF__CLI_PRINT_TCLAP_ARGUMENTS`              | `\x1B[95m[CLI-TCLAP-CNTNT]\033[0m` | Tells the CLI to print out the parsed arguments available.                                       |









