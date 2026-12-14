#!/usr/bin/env python3
"""Checks the CI evaluation options of the sqfvm CLI end to end.

Each scenario runs sqfvm with --report-json (and friends) and validates the
exit code, the console output and the JSON report: first against the report
schema, then against what the scenario's fixture is known to produce.

    check_report.py --sqfvm <path> --tests-dir <tests/cli> --work-dir <dir> SCENARIO

Exits 0 on success, 1 on failure.
"""

import argparse
import json
import os
import re
import subprocess
import sys

MAX_LISTED = 2000
ENTRY_KEYS = {"level", "code", "file", "line", "column", "message"}
UNIMPLEMENTED_KEYS = {"command", "count", "file", "line", "column"}
REPORT_KEYS = {"sqfvm", "exitCode", "counts", "errors", "warnings", "unimplemented"}
OPTIONAL_REPORT_KEYS = {"errorsTruncated", "warningsTruncated", "compileCheck"}

# Message codes (src/runtime/logging.h, src/cli/run_report.hpp).
INDEX_OUT_OF_RANGE = 60009
STACKTRACE = 60001
ERROR_MESSAGE = 60043
ASSIGNING_NIL = 60091
NOT_IMPLEMENTED = 60097
SQF_PARSE_ERROR = 30015
CLI_SUPPRESS_IGNORED = 90001
CLI_INPUT_ERROR = 90002


class CheckFailed(Exception):
    pass


def expect(condition, message):
    if not condition:
        raise CheckFailed(message)


def observed_exit_code(returncode):
    # subprocess reports what the OS reports: 0-255 on POSIX, the unsigned
    # 32 bit value on Windows. The report must say the same.
    return returncode


class Context:
    def __init__(self, arguments):
        self.sqfvm = arguments.sqfvm
        self.tests_dir = os.path.abspath(arguments.tests_dir)
        self.work_dir = os.path.abspath(arguments.work_dir)
        self.repo_root = os.path.abspath(os.path.join(self.tests_dir, "..", ".."))
        os.makedirs(self.work_dir, exist_ok=True)
        self.runs = 0

    def script(self, name):
        return os.path.join(self.tests_dir, "scripts", name)

    def fixture(self, *parts):
        return os.path.join(self.tests_dir, "compile_check", *parts)

    def write_script(self, name, content):
        path = os.path.join(self.work_dir, name)
        with open(path, "wb") as handle:
            handle.write(content)
        return path

    def run(self, arguments, expect_exit=None):
        """Runs sqfvm with a fresh --report-json; returns (returncode, stdout, report)."""
        self.runs += 1
        report_path = os.path.join(self.work_dir, "report{0}.json".format(self.runs))
        if os.path.exists(report_path):
            os.remove(report_path)
        command = [self.sqfvm, "-a", "--no-execute-print", "--report-json", report_path] + arguments
        print("$ " + " ".join(command))
        completed = subprocess.run(
            command, cwd=self.work_dir, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300)
        stdout = completed.stdout.decode("utf-8", errors="replace")
        print(stdout)
        print("exit code: {0}".format(completed.returncode))
        if expect_exit is not None:
            expect(completed.returncode == expect_exit,
                   "expected exit code {0}, got {1}".format(expect_exit, completed.returncode))
        report = load_report(report_path)
        validate_report(report, completed.returncode)
        return completed.returncode, stdout, report


def load_report(path):
    expect(os.path.isfile(path), "report {0} was not written".format(path))
    with open(path, "rb") as handle:
        raw = handle.read()
    try:
        text = raw.decode("utf-8")  # strict: the report must be valid UTF-8
    except UnicodeDecodeError as error:
        raise CheckFailed("report is not valid UTF-8: {0}".format(error))
    try:
        report = json.loads(text)
    except ValueError as error:
        raise CheckFailed("report is not valid JSON: {0}\n{1}".format(error, text))
    report["__raw__"] = raw
    return report


def validate_entry(entry, levels, where):
    expect(isinstance(entry, dict), "{0}: entry is not an object".format(where))
    expect(set(entry.keys()) == ENTRY_KEYS, "{0}: unexpected keys {1}".format(where, sorted(entry.keys())))
    expect(entry["level"] in levels, "{0}: unexpected level {1}".format(where, entry["level"]))
    for key in ("code", "line", "column"):
        expect(isinstance(entry[key], int) and not isinstance(entry[key], bool) and entry[key] >= 0,
               "{0}: {1} is not a non-negative integer".format(where, key))
    for key in ("file", "message"):
        expect(isinstance(entry[key], str), "{0}: {1} is not a string".format(where, key))
    message = entry["message"]
    expect("\x1b" not in message, "{0}: message contains an ANSI escape: {1!r}".format(where, message))
    expect(not re.match(r"^\[(FAT|ERR|WRN|INF|VBS|TRC)\]", message),
           "{0}: message still has a level prefix: {1!r}".format(where, message))
    expect(not re.match(r"^\[L\d+\|C\d+", message),
           "{0}: message still has a location prefix: {1!r}".format(where, message))


def validate_report(report, returncode):
    keys = set(report.keys()) - {"__raw__"}
    expect(REPORT_KEYS <= keys, "report misses keys: {0}".format(sorted(REPORT_KEYS - keys)))
    expect(keys <= REPORT_KEYS | OPTIONAL_REPORT_KEYS, "report has unknown keys: {0}".format(sorted(keys)))
    expect(isinstance(report["sqfvm"], str) and report["sqfvm"], "sqfvm is not a non-empty string")
    expect(report["exitCode"] == observed_exit_code(returncode),
           "exitCode {0} differs from the process exit code {1}".format(report["exitCode"], returncode))

    counts = report["counts"]
    expect(set(counts.keys()) == {"fatal", "error", "warning", "info"}, "unexpected counts keys")
    for key, value in counts.items():
        expect(isinstance(value, int) and value >= 0, "counts.{0} is not a non-negative integer".format(key))

    errors, warnings = report["errors"], report["warnings"]
    for index, entry in enumerate(errors):
        validate_entry(entry, {"error", "fatal"}, "errors[{0}]".format(index))
    for index, entry in enumerate(warnings):
        validate_entry(entry, {"warning"}, "warnings[{0}]".format(index))

    error_count = counts["fatal"] + counts["error"]
    if report.get("errorsTruncated"):
        expect(report["errorsTruncated"] is True, "errorsTruncated must be true when present")
        expect(len(errors) == MAX_LISTED and error_count > MAX_LISTED, "errors truncated inconsistently")
    else:
        expect(len(errors) == error_count, "{0} errors listed, counts say {1}".format(len(errors), error_count))
    if report.get("warningsTruncated"):
        expect(report["warningsTruncated"] is True, "warningsTruncated must be true when present")
        expect(len(warnings) == MAX_LISTED and counts["warning"] > MAX_LISTED, "warnings truncated inconsistently")
    else:
        expect(len(warnings) == counts["warning"],
               "{0} warnings listed, counts say {1}".format(len(warnings), counts["warning"]))

    unimplemented = report["unimplemented"]
    for index, entry in enumerate(unimplemented):
        expect(set(entry.keys()) == UNIMPLEMENTED_KEYS, "unimplemented[{0}]: unexpected keys".format(index))
        expect(isinstance(entry["command"], str) and entry["command"], "unimplemented[{0}]: no command".format(index))
        expect(isinstance(entry["count"], int) and entry["count"] > 0, "unimplemented[{0}]: bad count".format(index))
    ordering = [(-entry["count"], entry["command"]) for entry in unimplemented]
    expect(ordering == sorted(ordering), "unimplemented is not sorted by count desc, then name")

    if "compileCheck" in report:
        check = report["compileCheck"]
        expect({"files", "failed", "results"} <= set(check.keys()), "compileCheck misses keys")
        results = check["results"]
        expect(check["files"] == len(results), "compileCheck.files != len(results)")
        expect(check["failed"] == sum(1 for result in results if not result["ok"]), "compileCheck.failed is wrong")
        for index, result in enumerate(results):
            expect({"file", "ok", "errors"} <= set(result.keys()), "results[{0}] misses keys".format(index))
            expect(isinstance(result["ok"], bool), "results[{0}].ok is not a bool".format(index))
            expect(result["ok"] == (len(result["errors"]) == 0),
                   "results[{0}]: ok does not match its errors".format(index))
            for error_index, entry in enumerate(result["errors"]):
                validate_entry(entry, {"error", "fatal"}, "results[{0}].errors[{1}]".format(index, error_index))


def codes(entries):
    return [entry["code"] for entry in entries]


def same_file(left, right):
    return os.path.normcase(os.path.normpath(left)) == os.path.normcase(os.path.normpath(right))


# ---------------------------------------------------------------------------
# Scenarios
# ---------------------------------------------------------------------------

def scenario_runtime_error(context):
    script = context.script("runtime_error.sqf")

    _, _, report = context.run(["--fail-on-error", "-i", script], expect_exit=1)
    expect(report["counts"]["error"] == 1 and report["counts"]["fatal"] == 1,
           "expected one error and one fatal, got {0}".format(report["counts"]))
    error = report["errors"][0]
    expect(error["level"] == "error" and error["code"] == INDEX_OUT_OF_RANGE, "unexpected first error {0}".format(error))
    expect(same_file(error["file"], script), "error file {0} is not {1}".format(error["file"], script))
    expect(error["line"] == 2 and error["column"] > 0, "unexpected error location {0}".format(error))
    expect("exceeds the available range" in error["message"], "unexpected message {0!r}".format(error["message"]))
    fatal = report["errors"][1]
    expect(fatal["level"] == "fatal" and fatal["code"] == STACKTRACE, "unexpected second entry {0}".format(fatal))

    # Without --fail-on-error the exit code stays 0, the report is the same.
    _, _, report = context.run(["-i", script], expect_exit=0)
    expect(codes(report["errors"]) == [INDEX_OUT_OF_RANGE, STACKTRACE], "unexpected errors without the flag")

    # An explicit exitcode__ wins over --fail-on-error.
    _, _, report = context.run(["--fail-on-error", "-i", context.script("error_then_exitcode.sqf")], expect_exit=3)
    expect(codes(report["errors"]) == [INDEX_OUT_OF_RANGE], "unexpected errors {0}".format(report["errors"]))

    # Uncaught throw.
    _, _, report = context.run(["--fail-on-error", "-i", context.script("uncaught_throw.sqf")], expect_exit=1)
    expect(report["errors"][0]["code"] == ERROR_MESSAGE and report["errors"][0]["message"] == '[THROW] "uncaught"',
           "unexpected throw entry {0}".format(report["errors"][0]))

    # A clean run stays 0 with the flag.
    _, _, report = context.run(["--fail-on-error", "-i", context.script("clean.sqf")], expect_exit=0)
    expect(report["counts"]["error"] == 0 and report["counts"]["fatal"] == 0, "clean run has errors")
    expect(report["counts"]["info"] >= 1, "diag_log should count as info")

    # Parse errors count as well, and abort the run with a non-zero code.
    returncode, _, report = context.run(["--fail-on-error", "-i", context.script("parse_error.sqf")])
    expect(returncode != 0, "a parse error must not exit 0")
    expect(codes(report["errors"]) == [SQF_PARSE_ERROR], "unexpected errors {0}".format(report["errors"]))
    expect(report["errors"][0]["line"] == 2, "parse error should be reported on line 2")


def scenario_unimplemented(context):
    script = context.script("unimplemented.sqf")

    _, stdout, report = context.run(["--fail-on-error", "--report-unimplemented", "-i", script], expect_exit=0)
    unimplemented = report["unimplemented"]
    expect([(entry["command"], entry["count"]) for entry in unimplemented] ==
           [("librarycredits", 2), ("markasfinishedonsteam", 1)],
           "unexpected unimplemented list {0}".format(unimplemented))
    expect(same_file(unimplemented[0]["file"], script) and unimplemented[0]["line"] == 1,
           "librarycredits should first be called on line 1: {0}".format(unimplemented[0]))
    expect(unimplemented[1]["line"] == 3, "markasfinishedonsteam is called on line 3: {0}".format(unimplemented[1]))
    expect(codes(report["warnings"]) == [NOT_IMPLEMENTED] * 3, "expected three NOT IMPLEMENTED warnings")
    expect(report["warnings"][0]["message"] == "[NOT IMPLEMENTED] librarycredits",
           "unexpected warning message {0!r}".format(report["warnings"][0]["message"]))
    expect("Unimplemented commands called: 2 distinct, 3 calls" in stdout, "summary line missing")
    expect(re.search(r"^\s+2\s+librarycredits\s+first at .*unimplemented\.sqf:1:\d+\s*$", stdout, re.M),
           "summary line for librarycredits missing")

    _, _, report = context.run(["--fail-on-error", "--unimplemented-as-error", "-i", script], expect_exit=1)
    expect(report["counts"]["error"] == 3 and report["counts"]["warning"] == 0,
           "--unimplemented-as-error should turn the calls into errors: {0}".format(report["counts"]))
    expect(codes(report["errors"]) == [NOT_IMPLEMENTED] * 3, "unexpected errors {0}".format(report["errors"]))
    expect(len(report["unimplemented"]) == 2, "the unimplemented list must still be filled")


def scenario_suppress(context):
    script = context.script("nil_assign.sqf")

    _, stdout, report = context.run(["-i", script], expect_exit=0)
    expect(codes(report["warnings"]) == [ASSIGNING_NIL, ASSIGNING_NIL], "expected two nil assignment warnings")
    expect("Assigning nil to variable" in stdout, "warning should be printed")

    _, stdout, report = context.run(["--suppress-warning", str(ASSIGNING_NIL), "-i", script], expect_exit=0)
    expect(report["counts"]["warning"] == 0 and report["warnings"] == [], "suppressed warnings must not be counted")
    expect("Assigning nil to variable" not in stdout, "suppressed warning must not be printed")

    # Error codes cannot be suppressed: warn and keep the error.
    _, stdout, report = context.run(
        ["--fail-on-error", "--suppress-warning", str(INDEX_OUT_OF_RANGE), "-i", context.script("runtime_error.sqf")],
        expect_exit=1)
    expect(codes(report["warnings"]) == [CLI_SUPPRESS_IGNORED], "expected the ignored-suppression warning")
    expect(INDEX_OUT_OF_RANGE in codes(report["errors"]), "the error must still be reported")
    expect("Ignoring '--suppress-warning {0}'".format(INDEX_OUT_OF_RANGE) in stdout, "startup warning missing")

    # Suppressing NOT IMPLEMENTED drops it from the report entirely.
    _, _, report = context.run(["--suppress-warning", str(NOT_IMPLEMENTED), "-i", context.script("unimplemented.sqf")],
                               expect_exit=0)
    expect(report["warnings"] == [] and report["unimplemented"] == [], "suppressed stub calls must not be listed")


def compile_check_arguments(context, excludes):
    root = context.fixture()
    arguments = ["--compile-check", root, "-D", "CC_REQUIRED", "-v", root + "|/cc_fixture"]
    for pattern in excludes:
        arguments += ["--compile-check-exclude", pattern]
    return arguments


def scenario_compile_check(context):
    root = context.fixture()
    arguments = compile_check_arguments(context, ["known_bad/**", "**/skip_*.sqf"])
    _, stdout, report = context.run(arguments, expect_exit=1)
    check = report["compileCheck"]
    relative = [os.path.relpath(result["file"], root).replace(os.sep, "/") for result in check["results"]]
    expect(relative == ["UPPER.SQF", "bad.sqf", "good.sqf", "leak_define.sqf", "leak_undef.sqf", "leak_use.sqf",
                        "needs_define.sqf", "sub/with_include.sqf", "virtual_include.sqf"],
           "unexpected files checked: {0}".format(relative))
    expect(check["failed"] == 1 and check.get("excluded") == 2, "unexpected summary {0}".format(check))
    failed = [result for result in check["results"] if not result["ok"]]
    expect(len(failed) == 1 and relative[check["results"].index(failed[0])] == "bad.sqf", "only bad.sqf may fail")
    error = failed[0]["errors"][0]
    expect(error["code"] == SQF_PARSE_ERROR and error["line"] == 3 and same_file(error["file"], failed[0]["file"]),
           "unexpected compile error {0}".format(error))
    expect(failed[0]["errors"] == report["errors"], "compile errors must also be listed globally")
    expect("Compile check: 9 files, 1 failed" in stdout, "summary line missing")
    expect(re.search(r"^Compile check failed: .*bad\.sqf\s*$", stdout, re.M), "failed file line missing")

    # Everything that is broken excluded: exit 0, even with --fail-on-error.
    arguments = compile_check_arguments(context, ["known_bad/**", "**/skip_*.sqf", "BAD.sqf"])
    _, stdout, report = context.run(arguments + ["--fail-on-error"], expect_exit=0)
    expect(report["compileCheck"]["files"] == 8 and report["compileCheck"]["failed"] == 0, "expected 8 clean files")
    expect("Compile check: 8 files, 0 failed" in stdout, "summary line missing")

    # Missing -D, missing -v mapping and a missing input.
    missing = os.path.join(root, "does_not_exist")
    _, _, report = context.run(["--compile-check", root, "--compile-check", missing], expect_exit=1)
    failed = sorted(os.path.relpath(result["file"], root).replace(os.sep, "/")
                    for result in report["compileCheck"]["results"] if not result["ok"])
    expect(failed == ["bad.sqf", "does_not_exist", "known_bad/broken.sqf", "needs_define.sqf", "sub/skip_me.sqf",
                      "virtual_include.sqf"], "unexpected failures {0}".format(failed))
    last = report["compileCheck"]["results"][-1]
    expect(last["errors"][0]["code"] == CLI_INPUT_ERROR, "missing input should be reported with code 90002")


def scenario_escaping(context):
    script = context.write_script("escaping.sqf", (
        b'throw ("quote "" backslash \\ tab\t utf8 \xc3\xa9 \xe2\x82\xac latin1 \xe9 end"'
        b' + toString [7] + toString [27, 91, 51, 49, 109] + "red" + toString [27, 91, 48, 109]);\n'))
    _, _, report = context.run(["-i", script], expect_exit=0)
    message = report["errors"][0]["message"]
    expected = '[THROW] "quote "" backslash \\ tab\t utf8 é € latin1 � end\x07red"'
    expect(message == expected, "unexpected message {0!r}, expected {1!r}".format(message, expected))
    raw = report["__raw__"]
    for needle in (b'\\"', b"\\\\", b"\\t", b"\\u0007", b"\\ufffd", "é €".encode("utf-8")):
        expect(needle in raw, "report does not contain {0!r}".format(needle))
    expect(not re.search(rb"[\x00-\x09\x0b-\x1f]", raw), "report contains raw control characters")


def scenario_truncation(context):
    script = context.write_script("truncation.sqf", (
        b'for "_i" from 1 to 2050 do { try { private _value = [1] select 5; } catch {}; };\n'
        b'for "_i" from 1 to 2100 do { private _value = nil; };\n'))
    _, _, report = context.run(["-i", script], expect_exit=0)
    expect(report["counts"]["error"] == 2050 and report["counts"]["warning"] == 2100,
           "counts must stay exact: {0}".format(report["counts"]))
    expect(len(report["errors"]) == MAX_LISTED and report.get("errorsTruncated") is True, "errors not capped")
    expect(len(report["warnings"]) == MAX_LISTED and report.get("warningsTruncated") is True, "warnings not capped")


def scenario_error_code_table(context):
    """The CLI's list of error/fatal codes must match src/runtime/logging.h."""
    with open(os.path.join(context.repo_root, "src", "runtime", "logging.h"), encoding="utf-8") as handle:
        header = handle.read()
    declared = set()
    level = None
    for line in header.splitlines():
        match = re.search(r"static const loglevel level = loglevel::(\w+);", line)
        if match:
            level = match.group(1)
        match = re.search(r"static const size_t errorCode = (\d+);", line)
        if match and level in ("error", "fatal"):
            declared.add(int(match.group(1)))
    with open(os.path.join(context.repo_root, "src", "cli", "run_report.cpp"), encoding="utf-8") as handle:
        source = handle.read()
    table = re.search(r"error_codes\[\] = \{(.*?)\};", source, re.S)
    expect(table, "error_codes table not found in run_report.cpp")
    listed = set(int(value) for value in re.findall(r"\d+", table.group(1)))
    expect(declared, "no error codes found in logging.h")
    expect(listed == declared, "error_codes table out of sync with logging.h: missing {0}, extra {1}".format(
        sorted(declared - listed), sorted(listed - declared)))


SCENARIOS = {
    "runtime_error": scenario_runtime_error,
    "unimplemented": scenario_unimplemented,
    "suppress": scenario_suppress,
    "compile_check": scenario_compile_check,
    "escaping": scenario_escaping,
    "truncation": scenario_truncation,
    "error_code_table": scenario_error_code_table,
}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sqfvm", required=True)
    parser.add_argument("--tests-dir", required=True)
    parser.add_argument("--work-dir", required=True)
    parser.add_argument("scenario", choices=sorted(SCENARIOS))
    arguments = parser.parse_args()
    context = Context(arguments)
    try:
        SCENARIOS[arguments.scenario](context)
    except CheckFailed as failure:
        print("FAILED: {0}".format(failure))
        return 1
    print("OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
