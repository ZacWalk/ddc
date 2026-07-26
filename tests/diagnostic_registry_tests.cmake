cmake_minimum_required(VERSION 3.24)

if(NOT DEFINED SOURCE_DIR OR NOT DEFINED WORK_DIR)
    message(FATAL_ERROR "SOURCE_DIR and WORK_DIR are required")
endif()
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef run_id)
set(WORK_DIR "${WORK_DIR}/${run_id}")

function(check_registry name registry expected_result expected_output)
    set(case_dir "${WORK_DIR}/${name}")
    file(MAKE_DIRECTORY "${case_dir}/src" "${case_dir}/docs")
    file(WRITE "${case_dir}/src/test.c" "const char *code = \"ddc.test.example\";\n")
    if(ARGC GREATER 4)
        file(WRITE "${case_dir}/src/test.h" "${ARGV4}")
    endif()
    file(WRITE "${case_dir}/docs/diagnostic-codes.md" "${registry}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${case_dir}"
                -P "${SOURCE_DIR}/tests/check_diagnostic_registry.cmake"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error)
    if(expected_result STREQUAL "pass")
        if(NOT result EQUAL 0)
            message(FATAL_ERROR "${name}: expected success\n${output}${error}")
        endif()
    elseif(result EQUAL 0)
        message(FATAL_ERROR "${name}: expected failure\n${output}${error}")
    endif()
    if(NOT "${output}${error}" MATCHES "${expected_output}")
        message(FATAL_ERROR "${name}: unexpected result\n${output}${error}")
    endif()
endfunction()

check_registry(documented "| `ddc.test.example` | Example rule |\n"
               pass "All 1 emitted diagnostic codes")
check_registry(missing "| `ddc.test.unrelated` | Unrelated rule |\n"
               fail "missing from the registry")
check_registry(prose_only "Mentioning `ddc.test.example` is not a registry entry.\n"
               fail "missing from the registry")
check_registry(duplicate "| `ddc.test.example` | Rule |\n| `ddc.test.example` | Rule |\n"
               fail "Duplicate diagnostic registry entry")
check_registry(historical "| `ddc.test.example` | Rule |\n| `ddc.test.retired` | Reserved |\n"
               pass "All 1 emitted diagnostic codes")
check_registry(header_missing "| `ddc.test.example` | Rule |\n"
               fail "ddc.test.header" "#define CODE \"ddc.test.header\"\n")
check_registry(header_documented "| `ddc.test.example` | Rule |\n| `ddc.test.header` | Rule |\n"
               pass "All 2 emitted diagnostic codes" "#define CODE \"ddc.test.header\"\n")
