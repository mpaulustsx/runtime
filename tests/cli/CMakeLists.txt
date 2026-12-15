# Tests for the CI evaluation options of the CLI: --fail-on-error,
# --report-json, --report-unimplemented, --unimplemented-as-error,
# --suppress-warning, --compile-check(-exclude) and --parse-only exit codes.
#
# Exit codes and console output are checked with run_and_check.cmake (CMake
# only); the JSON report is checked by check_report.py, which is skipped when
# no python3 interpreter is available.

set(CLI_TESTS_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(CLI_SCRIPTS ${CLI_TESTS_DIR}/scripts)
set(CLI_FIXTURE ${CLI_TESTS_DIR}/compile_check)

# add_cli_test(<name> EXIT <code>|nonzero [STDOUT <regex>...] [REJECT <regex>] [MEMORY_KB <kilobytes>] ARGS <sqfvm args...>)
# Each STDOUT regex (at most three) must match a line of stdout, REJECT none.
# MEMORY_KB runs sqfvm with its virtual memory limited (ulimit -v, Linux).
function(add_cli_test name)
    cmake_parse_arguments(PARSE_ARGV 1 CLI "" "EXIT;REJECT;MEMORY_KB" "STDOUT;ARGS")
    if(DEFINED CLI_MEMORY_KB)
        set(defines -DSQFVM=/bin/sh -DEXPECT_EXIT=${CLI_EXIT})
        set(CLI_ARGS ${CLI_TESTS_DIR}/memory_limit.sh ${CLI_MEMORY_KB} $<TARGET_FILE:sqfvm> ${CLI_ARGS})
    else()
        set(defines -DSQFVM=$<TARGET_FILE:sqfvm> -DEXPECT_EXIT=${CLI_EXIT})
    endif()
    set(index "")
    foreach(regex IN LISTS CLI_STDOUT)
        list(APPEND defines "-DEXPECT_STDOUT${index}=${regex}")
        if(index STREQUAL "")
            set(index 2)
        else()
            math(EXPR index "${index} + 1")
        endif()
    endforeach()
    if(DEFINED CLI_REJECT)
        list(APPEND defines "-DREJECT_STDOUT=${CLI_REJECT}")
    endif()
    add_test(
        NAME "cli.${name}"
        COMMAND ${CMAKE_COMMAND} ${defines} -P ${CLI_TESTS_DIR}/run_and_check.cmake -- ${CLI_ARGS}
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    )
    set_tests_properties("cli.${name}" PROPERTIES TIMEOUT 60)
endfunction()

set(RUN -a --no-execute-print)

# --fail-on-error
add_cli_test(fail_on_error.runtime_error EXIT 1
    ARGS ${RUN} --fail-on-error -i ${CLI_SCRIPTS}/runtime_error.sqf)
add_cli_test(fail_on_error.runtime_error_without_flag EXIT 0
    STDOUT "exceeds the available range"
    ARGS ${RUN} -i ${CLI_SCRIPTS}/runtime_error.sqf)
add_cli_test(fail_on_error.exitcode_wins EXIT 3
    ARGS ${RUN} --fail-on-error -i ${CLI_SCRIPTS}/error_then_exitcode.sqf)
add_cli_test(fail_on_error.uncaught_throw EXIT 1
    ARGS ${RUN} --fail-on-error -i ${CLI_SCRIPTS}/uncaught_throw.sqf)
add_cli_test(fail_on_error.clean EXIT 0
    ARGS ${RUN} --fail-on-error -i ${CLI_SCRIPTS}/clean.sqf)

# A fatal error prints a stack trace of every frame, also of frames that have
# not started yet or have no instructions, instead of crashing the VM
add_cli_test(stacktrace.unstarted_frames EXIT 0
    STDOUT "\\[FAT\\] .*Stacktrace:< +1 of 4> .*stacktrace_unstarted_frames\\.sqf"
           "< +3 of 4> .*stacktrace_unstarted_frames\\.sqf"
           "< +4 of 4> .*stacktrace_unstarted_frames\\.sqf"
    REJECT "\\[DIAG_LOG\\] never reached"
    ARGS ${RUN} -i ${CLI_SCRIPTS}/stacktrace_unstarted_frames.sqf)

# An error in a UI event handler is logged with its stack trace and ends only
# the handler; it still counts for --fail-on-error
add_cli_test(ui.handler_error EXIT 1
    STDOUT "\\[ERR\\] .*ui_handler_error\\.sqf.*exceeds the available range"
           "\\[FAT\\] .*Stacktrace:< +1 of [0-9]+> .*ui_handler_error\\.sqf"
           "\\[DIAG_LOG\\] after$"
    REJECT "\\[DIAG_LOG\\] never reached"
    ARGS ${RUN} --fail-on-error -i ${CLI_SCRIPTS}/ui_handler_error.sqf)

# A malformed or over-long hex constant in a UI config number expression
# leaves the property at its default instead of aborting the VM
add_cli_test(ui.config_hex EXIT 0
    STDOUT "\\[DIAG_LOG\\] \\[empty,\\[0,26,31,0\\]\\]$"
           "\\[DIAG_LOG\\] \\[long,true\\]$"
           "\\[DIAG_LOG\\] after$"
    ARGS ${RUN} --fail-on-error --input-config ${CLI_SCRIPTS}/ui_config_hex.cpp -i ${CLI_SCRIPTS}/ui_config_hex.sqf)

# --parse-only must not exit 0 on a parse error
add_cli_test(parse_only.parse_error EXIT nonzero
    ARGS ${RUN} --parse-only -i ${CLI_SCRIPTS}/parse_error.sqf)
add_cli_test(parse_only.clean EXIT 0
    ARGS ${RUN} --parse-only -i ${CLI_SCRIPTS}/clean.sqf)

# Unimplemented (stub) commands
add_cli_test(unimplemented.summary EXIT 0
    STDOUT "Unimplemented commands called: 2 distinct, 3 calls"
           "^ +2  librarycredits +first at .*unimplemented\\.sqf:1:[0-9]+$"
           "^ +1  markasfinishedonsteam  first at .*unimplemented\\.sqf:3:[0-9]+$"
    ARGS ${RUN} --fail-on-error --report-unimplemented -i ${CLI_SCRIPTS}/unimplemented.sqf)
add_cli_test(unimplemented.as_error EXIT 1
    STDOUT "\\[ERR\\] .*\\[NOT IMPLEMENTED\\] librarycredits"
    ARGS ${RUN} --fail-on-error --unimplemented-as-error -i ${CLI_SCRIPTS}/unimplemented.sqf)

# --suppress-warning (60091: "Assigning nil to variable")
add_cli_test(suppress_warning.not_suppressed EXIT 0
    STDOUT "Assigning nil to variable"
    ARGS ${RUN} -i ${CLI_SCRIPTS}/nil_assign.sqf)
add_cli_test(suppress_warning.suppressed EXIT 0
    REJECT "Assigning nil to variable"
    ARGS ${RUN} --suppress-warning 60091 -i ${CLI_SCRIPTS}/nil_assign.sqf)
add_cli_test(suppress_warning.error_code_ignored EXIT 1
    STDOUT "Ignoring '--suppress-warning 60009'" "exceeds the available range"
    ARGS ${RUN} --fail-on-error --suppress-warning 60009 -i ${CLI_SCRIPTS}/runtime_error.sqf)

# break outside of any loop: a warning, then the script carries on
add_cli_test(break.outside_loop EXIT 0
    STDOUT "\\[WRN\\] .*break_outside_loop\\.sqf.*\\[break\\] Not inside of a loop, ignored\\."
           "\\[DIAG_LOG\\] after break$"
           "\\[DIAG_LOG\\] after break in a function$"
    ARGS ${RUN} --fail-on-error -i ${CLI_SCRIPTS}/break_outside_loop.sqf)

# loadFile through a virtual mapping; a missing file or a directory is a
# warning and "", no [ERR] (and no crash)
add_cli_test(loadfile.mapped EXIT 0
    STDOUT "\\[DIAG_LOG\\] mapped: #define LOADFILE_MAPPED 1\\|LOADFILE_MAPPED$"
           "\\[DIAG_LOG\\] any case: true$"
           "\\[DIAG_LOG\\] missing: '' directory: ''$"
    REJECT "\\[ERR\\]"
    ARGS ${RUN} --fail-on-error -v "${CLI_SCRIPTS}/loadfile_data|/x/vm_loadfile"
         -i ${CLI_SCRIPTS}/loadfile_mapped.sqf)

# The artillery tests with classname checks on, so the battery takes its
# loadout and turret maxElev from CfgVehicles (run.inventory_artillery_config
# covers the same file without them)
add_cli_test(artillery_config.classname_checks EXIT 0
    STDOUT "\\[DIAG_LOG\\] 12 out of 12 tests passed\\.$"
    REJECT "\\[(ERR|WRN)\\]"
    ARGS ${RUN} -c --max-runtime 1000 -v "${CLI_TESTS_DIR}/..|/sqfvm_tests"
         --input-sqf ${CLI_TESTS_DIR}/../framework.sqf --input-config ${CLI_TESTS_DIR}/../config.cpp
         --sqf "\"/sqfvm_tests/sqf/inventory_artillery_config.sqf\" call test_fnc_run_from_file")

# Inventory side table: states of replaced containers must not pile up.
# sqfvm itself runs in less than 50 MB; without the sweep this loop needs
# about 390 MB and dies with std::bad_alloc under the limit. Linux only:
# other systems do not all support ulimit -v.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_cli_test(memory.replaced_container_states EXIT 0
        STDOUT "\\[DIAG_LOG\\] done$"
        MEMORY_KB 150000
        ARGS ${RUN} --fail-on-error -i ${CLI_SCRIPTS}/container_states_memory.sqf)
endif()

# --compile-check / --compile-check-exclude
set(COMPILE_CHECK --compile-check ${CLI_FIXTURE} -D CC_REQUIRED "-v" "${CLI_FIXTURE}|/cc_fixture"
    --compile-check-exclude "known_bad/**" --compile-check-exclude "**/skip_*.sqf")
add_cli_test(compile_check.one_failure EXIT 1
    STDOUT "Compile check failed: .*bad\\.sqf" "Compile check: 9 files, 1 failed"
    REJECT "Compile check failed: .*(good|with_include|virtual_include|leak_use|UPPER)"
    ARGS -a ${COMPILE_CHECK})
add_cli_test(compile_check.all_good EXIT 0
    STDOUT "Compile check: 8 files, 0 failed"
    ARGS -a ${COMPILE_CHECK} --compile-check-exclude "bad.sqf")
add_cli_test(compile_check.without_define EXIT 1
    STDOUT "Compile check failed: .*needs_define\\.sqf" "Compile check: 9 files, 2 failed"
    ARGS -a --compile-check ${CLI_FIXTURE} "-v" "${CLI_FIXTURE}|/cc_fixture"
         --compile-check-exclude "known_bad/**" --compile-check-exclude "**/skip_*.sqf")
add_cli_test(compile_check.then_run EXIT 1
    STDOUT "Compile check: 1 files, 1 failed" "\\[DIAG_LOG\\] clean"
    ARGS ${RUN} --compile-check ${CLI_FIXTURE}/bad.sqf -i ${CLI_SCRIPTS}/clean.sqf)

# JSON report content
find_package(Python3 COMPONENTS Interpreter QUIET)
foreach(scenario runtime_error unimplemented suppress compile_check escaping truncation error_code_table)
    if(Python3_Interpreter_FOUND)
        add_test(
            NAME "cli.report.${scenario}"
            COMMAND ${Python3_EXECUTABLE} ${CLI_TESTS_DIR}/check_report.py
                    --sqfvm $<TARGET_FILE:sqfvm>
                    --tests-dir ${CLI_TESTS_DIR}
                    --work-dir ${CMAKE_CURRENT_BINARY_DIR}/report.${scenario}
                    ${scenario}
        )
        set_tests_properties("cli.report.${scenario}" PROPERTIES TIMEOUT 300)
    else()
        add_test(NAME "cli.report.${scenario}" COMMAND ${CMAKE_COMMAND} -E echo "SKIPPED: python3 not found")
        set_tests_properties("cli.report.${scenario}" PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED")
    endif()
endforeach()

# Placement radius of createUnit/createVehicle/createAgent: a radius below
# 0.5 used to be a modulo by zero that killed the VM with SIGFPE.
add_cli_test(units.placement_radius EXIT 0
    STDOUT "\\[DIAG_LOG\\] \\[placed,true,true,true,true\\]$"
    ARGS ${RUN} --fail-on-error -i ${CLI_SCRIPTS}/placement_radius.sqf)

# getVariable/setVariable on a group used to cast the right operand to a
# group and kill the VM with SIGSEGV.
add_cli_test(groups.variables EXIT 0
    STDOUT "\\[DIAG_LOG\\] \\[group variables,5,x,2,true\\]$"
    ARGS ${RUN} --fail-on-error -i ${CLI_SCRIPTS}/group_variables.sqf)

# lockWP and enableGunLights: every valid form runs without a warning (they
# used to hit the NOT IMPLEMENTED stub), objNull, grpNull, groupless units
# and unknown modes are a warning each.
add_cli_test(units.group_orders EXIT 0
    STDOUT "\\[DIAG_LOG\\] valid forms done$"
    REJECT "\\[WRN\\]|\\[ERR\\]|NOT IMPLEMENTED"
    ARGS ${RUN} --fail-on-error -i ${CLI_SCRIPTS}/group_orders.sqf)
add_cli_test(units.group_orders_invalid EXIT 0
    STDOUT "\\[WRN\\] .*group_orders_invalid\\.sqf.*\\[lockWP\\] The unit has no group, ignored\\.$"
           "\\[WRN\\] .*group_orders_invalid\\.sqf.*\\[enableGunLights\\] Unknown mode 'dim', ignored\\.$"
           "\\[DIAG_LOG\\] invalid forms done$"
    ARGS ${RUN} --fail-on-error -i ${CLI_SCRIPTS}/group_orders_invalid.sqf)

# Units side table: the states of deleted objects and groups must not pile
# up. sqfvm itself runs in less than 50 MB; without the deletion hooks the
# two loops need about 500 MB and 750 MB and die with std::bad_alloc under
# the limit. Linux only: other systems do not all support ulimit -v.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_cli_test(memory.deleted_units_states EXIT 0
        STDOUT "\\[DIAG_LOG\\] \\[done,0,0\\]$"
        MEMORY_KB 150000
        ARGS ${RUN} --fail-on-error -i ${CLI_SCRIPTS}/units_states_memory.sqf)
endif()
