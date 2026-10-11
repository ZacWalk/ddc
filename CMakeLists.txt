cmake_minimum_required(VERSION 3.24)
project(ddc VERSION 0.2.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
# Inside another project, through add_subdirectory or FetchContent, ddc brings
# the library ddc::core (include/ddc.h) and leaves that project's output
# directories, runtime library and tests alone; its ddc executable is built
# only on request.
if(PROJECT_IS_TOP_LEVEL OR DD_WORKSPACE_BUILD)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
endif()

option(DDC_PEDANTIC "Require warning-free, strictly conforming C11 with GCC or Clang" OFF)
option(DDC_SANITIZE "Instrument ddc and its tests with ASan (and fatal UBSan with GCC)" OFF)
if(DDC_SANITIZE)
    if(MSVC)
        string(REGEX REPLACE "/RTC[1csu]+" "" CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG}")
        set(CMAKE_MSVC_RUNTIME_CHECKS "")
        add_compile_options(/fsanitize=address)
        add_link_options(/INCREMENTAL:NO)
    elseif(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    else()
        add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address)
    endif()
endif()
if(DDC_PEDANTIC)
    if(NOT CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$" OR MSVC)
        message(FATAL_ERROR "DDC_PEDANTIC requires GCC or Clang with a GNU-style command line")
    endif()
    add_compile_options(-pedantic-errors -Wall -Wextra -Werror)
endif()

if(MSVC)
    foreach(lang C CXX)
        string(REPLACE "/Ob1" "/Ob2" CMAKE_${lang}_FLAGS_RELWITHDEBINFO "${CMAKE_${lang}_FLAGS_RELWITHDEBINFO}")
    endforeach()
    if(PROJECT_IS_TOP_LEVEL OR DD_WORKSPACE_BUILD)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_compile_options(/W4 /WX /utf-8)
endif()

if(PROJECT_IS_TOP_LEVEL OR DD_WORKSPACE_BUILD)
    include(FetchContent)
    include(ExternalProject)
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/dependencies.cmake")
    dd_load_dependencies("${CMAKE_CURRENT_SOURCE_DIR}/cmake/dd-dependencies.json")
endif()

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

# The headers ddc supplies are part of the compiler: crt/ as C strings.
file(GLOB DDC_CRT_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/crt/*.h")
add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/crt_headers.c"
    COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/crt"
            "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/generated/crt_headers.c"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_headers.cmake"
    DEPENDS ${DDC_CRT_HEADERS} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_headers.cmake"
    VERBATIM)

# Compiler core, kept as a library so the driver and the tests share one build.
# Its interface is include/ddc.h; its other headers are for ddc's own programs.
add_library(ddc_core STATIC
    src/util.c
    src/diag.c
    src/constant.c
    src/target.c
    src/lex.c
    src/crt.c
    "${CMAKE_CURRENT_BINARY_DIR}/generated/crt_headers.c"
    src/pp.c
    src/type.c
    src/parse.c
    src/intrin.c
    src/ir.c
    src/lower.c
    src/egraph.c
    src/opt.c
    src/x64.c
    src/x64_encode.c
    src/coff.c
    src/i86.c
    src/i86_encode.c
    src/dos_link.c
    src/api.c
    src/driver.c
)
add_library(ddc::core ALIAS ddc_core)
target_include_directories(ddc_core
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_BINARY_DIR}/generated")

# What ddc's own programs, the driver and the tests, share with the library
# beyond its interface: the internal headers and the CRT's names.
function(ddc_internal target)
    target_include_directories(${target} PRIVATE
        "${PROJECT_SOURCE_DIR}/src" "${PROJECT_BINARY_DIR}/generated")
    if(MSVC)
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
endfunction()

ddc_internal(ddc_core)
if(NOT MSVC)
    target_compile_options(ddc_core PRIVATE -Wall -Wextra)
endif()

add_executable(ddc src/main.c)
ddc_internal(ddc)
target_link_libraries(ddc PRIVATE ddc_core)
if(NOT PROJECT_IS_TOP_LEVEL AND NOT DD_WORKSPACE_BUILD)
    set_target_properties(ddc PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()

if(PROJECT_IS_TOP_LEVEL OR DD_WORKSPACE_BUILD)
    include(CTest)
endif()
if((PROJECT_IS_TOP_LEVEL OR DD_WORKSPACE_BUILD) AND BUILD_TESTING)
    add_executable(ddc_unit_tests tests/unit/test_main.c tests/unit/unit_tests.c tests/unit/coff_tests.c
                   tests/unit/x64_encode_tests.c tests/unit/conformance_tests.c
                   tests/unit/pp_directive_tests.c tests/unit/dos_tests.c)
    ddc_internal(ddc_unit_tests)
    target_link_libraries(ddc_unit_tests PRIVATE ddc_core)
    add_test(NAME ddc_unit COMMAND ddc_unit_tests)
    set_tests_properties(ddc_unit PROPERTIES TIMEOUT 60 LABELS ddc)

    # include/dd.h and tests/dd_test.h are vendored copies of dd's; this fails
    # when they differ from a sibling dd checkout. dd_c_target is not applied,
    # because it sets C17 and a warning set that ddc's C11 floor and its own
    # warnings (docs/bootstrap.md) do not take.
    add_test(NAME dd-h COMMAND "${CMAKE_COMMAND}" "-DROOT=${PROJECT_SOURCE_DIR}"
                               -P "${PROJECT_SOURCE_DIR}/cmake/dd-h.cmake")
    set_tests_properties(dd-h PROPERTIES TIMEOUT 30 LABELS "ddc;headless")

    add_test(NAME ddc_help COMMAND ddc --help)
    set_tests_properties(ddc_help PROPERTIES PASS_REGULAR_EXPRESSION "Usage:" TIMEOUT 30 LABELS ddc)
    add_test(NAME ddc_driver
             COMMAND "${CMAKE_COMMAND}" "-DDDC=$<TARGET_FILE:ddc>"
                     "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/driver_tests.cmake")
    set_tests_properties(ddc_driver PROPERTIES TIMEOUT 30 LABELS ddc)

    add_test(NAME ddc_diagnostic_registry
             COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_diagnostic_registry.cmake")
    set_tests_properties(ddc_diagnostic_registry PROPERTIES TIMEOUT 30 LABELS ddc)
    add_test(NAME ddc_diagnostic_registry_tests
             COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
                     "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/diagnostic-registry-tests"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/diagnostic_registry_tests.cmake")
    set_tests_properties(ddc_diagnostic_registry_tests PROPERTIES TIMEOUT 30 LABELS ddc)

    # The DOS target, on any host: tests/dos runs in libdos's emulator, demu,
    # and libdos's own programs are built by ddc's driver and by demu --cc,
    # which embeds ddc's library, and compared. demu comes from a built sibling
    # checkout of libdos, or -DDDC_DEMU; without it, or without libdos's
    # sources, these tests report themselves skipped.
    set(DDC_LIBDOS "${CMAKE_CURRENT_SOURCE_DIR}/../libdos" CACHE PATH "libdos's sources, for the DOS tests")
    if(WIN32)
        set(ddc_demu_names demu.exe demu-d.exe)
    else()
        set(ddc_demu_names demu demu-d)
    endif()
    find_program(DDC_DEMU NAMES ${ddc_demu_names} PATHS "${DDC_LIBDOS}/exe" NO_DEFAULT_PATH
                 DOC "libdos's DOS emulator, which runs the DOS tests")
    option(DDC_REQUIRE_DEMU "Fail if the DOS execution tests cannot run" OFF)
    if(DDC_REQUIRE_DEMU AND NOT EXISTS "${DDC_DEMU}")
        message(FATAL_ERROR "DDC_REQUIRE_DEMU is ON; set DDC_DEMU to a built demu executable")
    endif()
    add_test(NAME ddc_dos_driver
             COMMAND "${CMAKE_COMMAND}" "-DDDC=$<TARGET_FILE:ddc>"
                     "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/dos-driver"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/dos_driver_tests.cmake")
    set_tests_properties(ddc_dos_driver PROPERTIES TIMEOUT 30 LABELS ddc)
    add_test(NAME ddc_dos
             COMMAND "${CMAKE_COMMAND}" "-DDDC=$<TARGET_FILE:ddc>" "-DDEMU=${DDC_DEMU}"
                     "-DREQUIRE_DEMU=${DDC_REQUIRE_DEMU}"
                     "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}" "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/dos"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_dos_tests.cmake")
    set_tests_properties(ddc_dos PROPERTIES TIMEOUT 900 LABELS ddc SKIP_REGULAR_EXPRESSION "tests skipped")
    add_test(NAME ddc_dos_libdos
             COMMAND "${CMAKE_COMMAND}" "-DDDC=$<TARGET_FILE:ddc>" "-DDEMU=${DDC_DEMU}" "-DLIBDOS=${DDC_LIBDOS}"
                     "-DREQUIRE_DEMU=${DDC_REQUIRE_DEMU}"
                     "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}" "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/dos-libdos"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_dos_libdos_tests.cmake")
    set_tests_properties(ddc_dos_libdos PROPERTIES TIMEOUT 900 LABELS ddc SKIP_REGULAR_EXPRESSION "tests skipped")
    add_test(NAME ddc_dos_map
             COMMAND ddc --target=dos --cpu=386 --stack=4096 --map -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/dos/include"
                     "${CMAKE_CURRENT_SOURCE_DIR}/tests/dos/linked.c"
                     "${CMAKE_CURRENT_SOURCE_DIR}/tests/dos/units/linked_other.c"
                     -o "${CMAKE_CURRENT_BINARY_DIR}/dos-map.com")
    set_tests_properties(ddc_dos_map PROPERTIES PASS_REGULAR_EXPRESSION "0100h +[0-9]+  __ddc_start" TIMEOUT 30
                                                LABELS ddc)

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
        ddc_internal(ddc_ir_generate)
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

        foreach(emitter coff masm)
            add_test(NAME ddc_bootstrap_${emitter}
                     COMMAND "${DDC_PWSH}" -NoProfile -File
                             "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_bootstrap_tests.ps1"
                             -Ddc $<TARGET_FILE:ddc>
                             -SourceDir "${CMAKE_CURRENT_SOURCE_DIR}"
                             -GeneratedDir "${CMAKE_CURRENT_BINARY_DIR}/generated"
                             -WorkDir "${CMAKE_CURRENT_BINARY_DIR}/bootstrap-${emitter}"
                             -Emitter ${emitter})
            set_tests_properties(ddc_bootstrap_${emitter} PROPERTIES TIMEOUT 900 LABELS ddc)
        endforeach()

        # In the workspace checkout only: a clone alone has no sibling to build.
        set(_ddc_vector "${CMAKE_CURRENT_SOURCE_DIR}/../vector-experiments")
        if(EXISTS "${_ddc_vector}/src/vx_arch_x86.c")
            foreach(emitter coff masm)
                add_test(NAME ddc_vector_experiments_${emitter}
                         COMMAND "${DDC_PWSH}" -NoProfile -File
                                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_vector_experiments_tests.ps1"
                                 -Ddc $<TARGET_FILE:ddc>
                                 -VectorDir "${_ddc_vector}"
                                 -WorkDir "${CMAKE_CURRENT_BINARY_DIR}/vector-experiments-${emitter}"
                                 -CMake "${CMAKE_COMMAND}"
                                 -Emitter ${emitter})
                set_tests_properties(ddc_vector_experiments_${emitter} PROPERTIES TIMEOUT 300 LABELS ddc)
            endforeach()
        endif()
    endif()
    if(DDC_SANITIZE AND MSVC)
        # CTest can be called directly from a shell without vcvarsall; its children still need MSVC's ASan DLL.
        if(NOT EXISTS "${DDC_MSVC_BIN}/clang_rt.asan_dynamic-x86_64.dll")
            message(FATAL_ERROR "MSVC AddressSanitizer runtime not found in ${DDC_MSVC_BIN}")
        endif()
        get_property(_ddc_tests DIRECTORY PROPERTY TESTS)
        set_tests_properties(${_ddc_tests} PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${DDC_MSVC_BIN}")
    endif()
endif()
