cmake_minimum_required(VERSION 3.24)
project(ddc VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

option(DDC_PEDANTIC "Require warning-free, strictly conforming C11 with GCC or Clang" OFF)
if(DDC_PEDANTIC)
    if(NOT CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$" OR MSVC)
        message(FATAL_ERROR "DDC_PEDANTIC requires GCC or Clang with a GNU-style command line")
    endif()
    add_compile_options(-pedantic-errors -Wall -Wextra -Werror -Wno-unused-parameter)
endif()

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

include(FetchContent)
include(ExternalProject)
include("${CMAKE_CURRENT_SOURCE_DIR}/.dd/dependencies.cmake")
dd_load_dependencies("${CMAKE_CURRENT_SOURCE_DIR}/cmake/dd-dependencies.json")

# ddc shells out to the assembler and linker, so record where CMake found them.
set(DDC_ML64_PATH "")
set(DDC_LINK_PATH "")
set(DDC_LIB_PATHS "")
if(MSVC)
    get_filename_component(DDC_MSVC_BIN "${CMAKE_C_COMPILER}" DIRECTORY)
    find_program(DDC_ML64 NAMES ml64 HINTS "${DDC_MSVC_BIN}" NO_DEFAULT_PATH)
    find_program(DDC_LINK NAMES link HINTS "${DDC_MSVC_BIN}" NO_DEFAULT_PATH)
    if(DDC_ML64)
        file(TO_NATIVE_PATH "${DDC_ML64}" DDC_ML64_NATIVE)
        string(REPLACE "\\" "\\\\" DDC_ML64_PATH "${DDC_ML64_NATIVE}")
    endif()
    if(DDC_LINK)
        file(TO_NATIVE_PATH "${DDC_LINK}" DDC_LINK_NATIVE)
        string(REPLACE "\\" "\\\\" DDC_LINK_PATH "${DDC_LINK_NATIVE}")
    endif()
    set(DDC_LIB_LIST "")
    foreach(entry IN LISTS CMAKE_C_IMPLICIT_LINK_DIRECTORIES)
        file(TO_NATIVE_PATH "${entry}" native)
        list(APPEND DDC_LIB_LIST "${native}")
    endforeach()
    if(DEFINED ENV{LIB})
        string(REPLACE ";" ";" env_libs "$ENV{LIB}")
        foreach(entry IN LISTS env_libs)
            if(NOT entry STREQUAL "")
                file(TO_NATIVE_PATH "${entry}" native)
                list(APPEND DDC_LIB_LIST "${native}")
            endif()
        endforeach()
    endif()
    list(REMOVE_DUPLICATES DDC_LIB_LIST)
    string(JOIN ";" DDC_LIB_JOINED ${DDC_LIB_LIST})
    string(REPLACE "\\" "\\\\" DDC_LIB_PATHS "${DDC_LIB_JOINED}")
    message(STATUS "ddc assembler: ${DDC_ML64}")
    message(STATUS "ddc linker: ${DDC_LINK}")
    message(STATUS "ddc library paths: ${DDC_LIB_JOINED}")
endif()

configure_file("${CMAKE_CURRENT_SOURCE_DIR}/src/ddc_config.h.in"
               "${CMAKE_CURRENT_BINARY_DIR}/generated/ddc_config.h" @ONLY)

# Compiler core, kept as a library so the driver and the tests share one build.
add_library(ddc_core STATIC
    src/util.c
    src/diag.c
    src/lex.c
    src/pp.c
    src/type.c
    src/parse.c
    src/ir.c
    src/lower.c
    src/egraph.c
    src/opt.c
    src/x64.c
    src/x64_encode.c
    src/coff.c
    src/driver.c
)
target_include_directories(ddc_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_BINARY_DIR}/generated")

if(MSVC)
    target_compile_definitions(ddc_core PUBLIC _CRT_SECURE_NO_WARNINGS)
    target_compile_options(ddc_core PRIVATE /W4 /wd4100 /wd4244)
else()
    target_compile_options(ddc_core PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

add_executable(ddc src/main.c)
target_link_libraries(ddc PRIVATE ddc_core)

include(CTest)
if(BUILD_TESTING)
    add_executable(ddc_unit_tests tests/unit/unit_tests.c tests/unit/coff_tests.c
                   tests/unit/x64_encode_tests.c tests/unit/conformance_tests.c
                   tests/unit/pp_directive_tests.c)
    target_link_libraries(ddc_unit_tests PRIVATE ddc_core)
    add_test(NAME ddc_unit COMMAND ddc_unit_tests)
    set_tests_properties(ddc_unit PROPERTIES TIMEOUT 60 LABELS ddc)

    add_test(NAME ddc_help COMMAND ddc --help)
    set_tests_properties(ddc_help PROPERTIES PASS_REGULAR_EXPRESSION "Usage:" TIMEOUT 30 LABELS ddc)

    add_test(NAME ddc_diagnostic_registry
             COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_diagnostic_registry.cmake")
    set_tests_properties(ddc_diagnostic_registry PROPERTIES TIMEOUT 30 LABELS ddc)
    add_test(NAME ddc_diagnostic_registry_tests
             COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
                     "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/diagnostic-registry-tests"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/diagnostic_registry_tests.cmake")
    set_tests_properties(ddc_diagnostic_registry_tests PROPERTIES TIMEOUT 30 LABELS ddc)

    # End to end: compile, link and run each program under tests/exec. This
    # needs the MSVC assembler and linker, so it only runs on Windows.
    find_program(DDC_PWSH NAMES pwsh powershell)
    if(DDC_PWSH AND MSVC)
        add_test(NAME ddc_exec
                 COMMAND "${DDC_PWSH}" -NoProfile -File
                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_exec_tests.ps1"
                         -Ddc $<TARGET_FILE:ddc>
                         -SourceDir "${CMAKE_CURRENT_SOURCE_DIR}"
                         -WorkDir "${CMAKE_CURRENT_BINARY_DIR}/exec")
        set_tests_properties(ddc_exec PROPERTIES TIMEOUT 900 LABELS ddc)

        add_test(NAME ddc_link
                 COMMAND "${DDC_PWSH}" -NoProfile -File
                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_link_tests.ps1"
                         -Ddc $<TARGET_FILE:ddc>
                         -SourceDir "${CMAKE_CURRENT_SOURCE_DIR}"
                         -WorkDir "${CMAKE_CURRENT_BINARY_DIR}/link")
        set_tests_properties(ddc_link PROPERTIES TIMEOUT 300 LABELS ddc)

        add_library(ddc_coff_harness OBJECT tests/coff/harness.c)
        # ddc-produced executables use the release CRT in both compiler configurations.
        set_property(TARGET ddc_coff_harness PROPERTY MSVC_RUNTIME_LIBRARY MultiThreaded)
        add_test(NAME ddc_coff
                 COMMAND "${DDC_PWSH}" -NoProfile -File
                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_coff_tests.ps1"
                         -Ddc $<TARGET_FILE:ddc>
                         -SourceDir "${CMAKE_CURRENT_SOURCE_DIR}"
                         -WorkDir "${CMAKE_CURRENT_BINARY_DIR}/coff"
                         -Harness $<TARGET_OBJECTS:ddc_coff_harness>
                         -Linker "${DDC_LINK}"
                         -LibraryPaths "${DDC_LIB_JOINED}")
        set_tests_properties(ddc_coff PROPERTIES TIMEOUT 180 LABELS ddc)
        add_test(NAME ddc_coff_exec
                 COMMAND "${DDC_PWSH}" -NoProfile -File
                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_exec_tests.ps1"
                         -Ddc $<TARGET_FILE:ddc>
                         -SourceDir "${CMAKE_CURRENT_SOURCE_DIR}"
                         -WorkDir "${CMAKE_CURRENT_BINARY_DIR}/coff-exec"
                         -DirectCoff)
        set_tests_properties(ddc_coff_exec PROPERTIES TIMEOUT 900 LABELS ddc)

        add_executable(ddc_ir_generate tests/ir/generate.c)
        target_link_libraries(ddc_ir_generate PRIVATE ddc_core)
        add_library(ddc_ir_harness OBJECT tests/ir/harness.c)
        set_property(TARGET ddc_ir_harness PROPERTY MSVC_RUNTIME_LIBRARY MultiThreaded)
        add_test(NAME ddc_ir_parity
                 COMMAND "${DDC_PWSH}" -NoProfile -File
                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_ir_tests.ps1"
                         -Generator $<TARGET_FILE:ddc_ir_generate>
                         -WorkDir "${CMAKE_CURRENT_BINARY_DIR}/ir-parity"
                         -Harness $<TARGET_OBJECTS:ddc_ir_harness>
                         -Assembler "${DDC_ML64}"
                         -Linker "${DDC_LINK}"
                         -LibraryPaths "${DDC_LIB_JOINED}")
        set_tests_properties(ddc_ir_parity PROPERTIES TIMEOUT 180 LABELS ddc)
    endif()
endif()
