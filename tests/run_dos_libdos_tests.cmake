# Builds libdos's own C programs with ddc's driver and with `demu --cc`, which
# compiles through ddc's library, runs every build in libdos's emulator, demu,
# and requires the driver's builds to print what demu's print and to exit with
# the same status.
#
#   cmake -DDDC=<ddc> -DDEMU=<demu> -DLIBDOS=<libdos sources> -DSOURCE_DIR=<repository>
#         -DWORK_DIR=<dir> -P tests/run_dos_libdos_tests.cmake
#
# The programs are examples/hello/hello.c, examples/bench/bench.c,
# examples/bench/roundtrip.c, tests/dos/libdos/libc_tour.c on dos/lib/libc.c,
# and examples/shell/shell.c driven through a script of its commands, one of
# which runs a program. The driver builds each at -O0 and -O2 for the 8086 and
# the 386; `demu --cc` builds it for the 8086 at -O2. Sizes are reported for
# the driver at -O2 and for demu.

foreach(required DDC DEMU LIBDOS SOURCE_DIR WORK_DIR)
	if(NOT DEFINED ${required})
		message(FATAL_ERROR "run_dos_libdos_tests.cmake needs -D${required}=...")
	endif()
endforeach()
if(NOT EXISTS "${DEMU}" OR NOT EXISTS "${LIBDOS}/examples/shell/shell.c")
	if(REQUIRE_DEMU)
		message(FATAL_ERROR "libdos program tests require demu ('${DEMU}') and libdos's sources ('${LIBDOS}')")
	endif()
	message(STATUS "libdos program tests skipped: they need demu ('${DEMU}') and libdos's sources ('${LIBDOS}'). "
	               "Build libdos beside ddc, or configure ddc with -DDDC_DEMU=<demu> -DDDC_LIBDOS=<libdos>.")
	return()
endif()

set(libc_flags -I "${LIBDOS}/dos/include" -I "${LIBDOS}/dos/lib")
set(programs hello bench roundtrip libc_tour shell)
set(hello_source "${LIBDOS}/examples/hello/hello.c")
set(hello_shows "Hello from C")
set(bench_source "${LIBDOS}/examples/bench/bench.c")
set(bench_shows "checksum 865786815")
set(roundtrip_source "${LIBDOS}/examples/bench/roundtrip.c")
set(roundtrip_shows "read 19 bytes")
set(libc_tour_source "${SOURCE_DIR}/tests/dos/libdos/libc_tour.c")
set(libc_tour_flags ${libc_flags})
set(libc_tour_shows "rand: 16838 5758 10113 17515 31051")
set(shell_source "${LIBDOS}/examples/shell/shell.c")
# The script's echo, and the program it runs.
set(shell_shows "hello from the script" "Hello from C")

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(script "${WORK_DIR}/shell-script.txt")
string(CONCAT commands "ver\r\n" "echo hello from the script\r\n" "dir *.TXT\r\n" "type README.TXT\r\n" "md SUB\r\n"
       "cd SUB\r\n" "cd\r\n" "cd ..\r\n" "rd SUB\r\n" "del NOSUCH.TXT\r\n" "hello\r\n" "nosuch\r\n" "help\r\n" "exit\r\n")
file(WRITE "${script}" "${commands}")

set(failed 0)

# Runs IMAGE from a fresh drive C: holding only what the program needs.
function(run_program name image cpu out_output out_status)
	set(root "${WORK_DIR}/root-${name}")
	file(REMOVE_RECURSE "${root}")
	file(MAKE_DIRECTORY "${root}")
	configure_file("${image}" "${root}/PROGRAM.COM" COPYONLY)
	set(input "")
	if(name STREQUAL "shell")
		configure_file("${WORK_DIR}/HELLO.COM" "${root}/HELLO.COM" COPYONLY)
		file(WRITE "${root}/README.TXT" "A file for TYPE to show.\r\nIts second line.\r\n")
		set(input INPUT_FILE "${script}")
	endif()
	execute_process(
		COMMAND "${DEMU}" -r "${root}" -cpu ${cpu} "${root}/PROGRAM.COM"
		WORKING_DIRECTORY "${root}"
		${input}
		TIMEOUT 120
		RESULT_VARIABLE status
		OUTPUT_VARIABLE output
		ERROR_VARIABLE errors)
	string(REPLACE "\r\n" "\n" output "${output}${errors}")
	set(${out_output} "${output}" PARENT_SCOPE)
	set(${out_status} "${status}" PARENT_SCOPE)
endfunction()

foreach(name IN LISTS programs)
	set(source "${${name}_source}")
	set(flags ${${name}_flags})
	set(reference "${WORK_DIR}/${name}-demu.com")
	execute_process(
		COMMAND "${DEMU}" --cc "${source}" ${flags} -o "${reference}"
		RESULT_VARIABLE status
		OUTPUT_VARIABLE output
		ERROR_VARIABLE output)
	if(NOT status EQUAL 0)
		message(SEND_ERROR "${name}: demu --cc could not build it (${status})\n${output}")
		math(EXPR failed "${failed} + 1")
		continue()
	endif()
	if(name STREQUAL "hello")
		configure_file("${reference}" "${WORK_DIR}/HELLO.COM" COPYONLY)
	endif()
	run_program(${name} "${reference}" 8086-strict expected expected_status)
	set(missing "")
	foreach(text IN LISTS ${name}_shows)
		string(FIND "${expected}" "${text}" shown)
		if(shown LESS 0)
			set(missing "${text}")
		endif()
	endforeach()
	if(NOT missing STREQUAL "")
		message(SEND_ERROR "${name}: demu's build did not show \"${missing}\"\n${expected}")
		math(EXPR failed "${failed} + 1")
		continue()
	endif()

	set(broken FALSE)
	foreach(cpu 8086 386)
		if(cpu STREQUAL "8086")
			set(emulated 8086-strict)
		else()
			set(emulated 386)
		endif()
		foreach(level -O0 -O2)
			set(image "${WORK_DIR}/${name}-${cpu}${level}.com")
			execute_process(
				COMMAND "${DDC}" --target=dos --cpu=${cpu} ${level} ${flags} "${source}" -o "${image}"
				RESULT_VARIABLE status
				OUTPUT_VARIABLE output
				ERROR_VARIABLE output)
			if(NOT status EQUAL 0)
				message(SEND_ERROR "${name} ${cpu} ${level}: ddc could not build it (${status})\n${output}")
				set(broken TRUE)
				break()
			endif()
			run_program(${name} "${image}" ${emulated} actual actual_status)
			if(NOT actual_status STREQUAL expected_status OR NOT actual STREQUAL expected)
				message(SEND_ERROR
					"${name} ${cpu} ${level}: differs from demu's build\n--- demu --cc (exit ${expected_status}) ---\n"
					"${expected}\n--- ddc (exit ${actual_status}) ---\n${actual}")
				set(broken TRUE)
				break()
			endif()
		endforeach()
		if(broken)
			break()
		endif()
	endforeach()
	if(broken)
		math(EXPR failed "${failed} + 1")
		continue()
	endif()
	file(SIZE "${WORK_DIR}/${name}-8086-O2.com" ddc_size)
	file(SIZE "${reference}" demu_size)
	message(STATUS "${name}: same output and exit status (${expected_status}); ${ddc_size} bytes from ddc -O2, "
	               "${demu_size} from demu --cc")
endforeach()

if(failed GREATER 0)
	message(FATAL_ERROR "${failed} libdos program(s) behave differently built by ddc's driver")
endif()
