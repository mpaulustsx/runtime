# Runs sqfvm and checks its exit code and output, without needing anything
# but CMake (ctest itself can only check "zero" / "non-zero").
#
#   cmake -DSQFVM=<path>
#         -DEXPECT_EXIT=<code>|nonzero
#         [-DEXPECT_STDOUT=<regex>] [-DEXPECT_STDOUT2=<regex>] [-DEXPECT_STDOUT3=<regex>]
#         [-DREJECT_STDOUT=<regex>]
#         -P run_and_check.cmake -- <sqfvm arguments...>
#
# Arguments after "--" are passed to sqfvm unchanged (they must not contain
# semicolons, which CMake would treat as list separators). The regular
# expressions are matched against each line of stdout on its own, so ".*"
# never spans lines; EXPECT_* must match at least one line, REJECT_STDOUT
# none.

if(NOT DEFINED SQFVM)
    message(FATAL_ERROR "SQFVM not set")
endif()
if(NOT DEFINED EXPECT_EXIT)
    message(FATAL_ERROR "EXPECT_EXIT not set")
endif()

set(arguments "")
set(collect FALSE)
math(EXPR last "${CMAKE_ARGC} - 1")
foreach(index RANGE ${last})
    set(argument "${CMAKE_ARGV${index}}")
    if(collect)
        list(APPEND arguments "${argument}")
    elseif(argument STREQUAL "--")
        set(collect TRUE)
    endif()
endforeach()

execute_process(
    COMMAND "${SQFVM}" ${arguments}
    RESULT_VARIABLE exit_code
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error_output
)

message("---- sqfvm ${arguments}")
message("---- stdout:\n${output}")
if(NOT error_output STREQUAL "")
    message("---- stderr:\n${error_output}")
endif()
message("---- exit code: ${exit_code}")

if(EXPECT_EXIT STREQUAL "nonzero")
    if(exit_code STREQUAL "0" OR NOT exit_code MATCHES "^-?[0-9]+$")
        message(FATAL_ERROR "Expected a non-zero exit code, got '${exit_code}'")
    endif()
elseif(NOT exit_code STREQUAL EXPECT_EXIT)
    message(FATAL_ERROR "Expected exit code ${EXPECT_EXIT}, got '${exit_code}'")
endif()

# One list element per line; protect semicolons from being list separators.
string(REPLACE ";" "<semicolon>" lines "${output}")
string(REPLACE "\r" "" lines "${lines}")
string(REPLACE "\n" ";" lines "${lines}")

function(any_line_matches regex result)
    set(${result} FALSE PARENT_SCOPE)
    foreach(line IN LISTS lines)
        if(line MATCHES "${regex}")
            set(${result} TRUE PARENT_SCOPE)
            return()
        endif()
    endforeach()
endfunction()

foreach(variable EXPECT_STDOUT EXPECT_STDOUT2 EXPECT_STDOUT3)
    if(DEFINED ${variable})
        any_line_matches("${${variable}}" matched)
        if(NOT matched)
            message(FATAL_ERROR "No line of stdout matches ${variable}: ${${variable}}")
        endif()
    endif()
endforeach()
if(DEFINED REJECT_STDOUT)
    any_line_matches("${REJECT_STDOUT}" matched)
    if(matched)
        message(FATAL_ERROR "A line of stdout matches REJECT_STDOUT: ${REJECT_STDOUT}")
    endif()
endif()
