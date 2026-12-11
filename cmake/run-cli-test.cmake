# Runs one TestRigCli check for CTest: the command must exit with EXPECT_EXIT
# and its output must contain every regex in EXPECT (@@-separated), the
# same checks build.sh --test makes with grep. Works the same on macOS and
# Windows, where there is no grep.
#
#   cmake -DCLI=<TestRigCli> -DPLUGIN=<.vst3> "-DARGS=--only@@denormals"
#         -DEXPECT_EXIT=0 "-DEXPECT=^OVERALL: PASS" -P run-cli-test.cmake
#
# ARGS and EXPECT are separated by @@, not ;, because add_test would split a
# ;-list into separate arguments.

string(REPLACE "@@" ";" ARGS "${ARGS}")
string(REPLACE "@@" ";" EXPECT "${EXPECT}")

execute_process(COMMAND "${CLI}" "${PLUGIN}" ${ARGS}
                RESULT_VARIABLE code
                OUTPUT_VARIABLE out
                ERROR_VARIABLE  err)
message("${out}")
if(err)
    message("${err}")
endif()

if(NOT "${code}" STREQUAL "${EXPECT_EXIT}")
    message(FATAL_ERROR "expected exit ${EXPECT_EXIT}, got ${code}")
endif()

# ^ means the start of a line, as it does for grep: CMake's regexes have no
# multi-line mode, so it becomes a newline, with one put before the output.
# (Not split into a list of lines: a [ in the output would stop the split.)
string(REPLACE "\r" "" text "\n${out}")
foreach(want IN LISTS EXPECT)
    string(REGEX REPLACE "^\\^" "\n" re "${want}")
    if(NOT text MATCHES "${re}")
        message(FATAL_ERROR "no line matching: ${want}")
    endif()
endforeach()
