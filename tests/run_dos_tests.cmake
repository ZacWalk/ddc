cmake_minimum_required(VERSION 3.24)

# Compiles every C program under tests/dos for DOS with ddc and runs it in
# libdos's emulator, demu.
#
#   cmake -DDDC=<ddc> -DDEMU=<demu> -DSOURCE_DIR=<repository> -DWORK_DIR=<dir>
#         [-DPROGRAMS=name,name] -P tests/run_dos_tests.cmake
#
# Each program is built at -O0 and -O2, for the 8086 and for the 386, and runs
# on demu's strict 8086 and on its 386 respectively. A run passes when it exits
# with status 0 and its standard output is NAME.expected, or "ok" and a newline
# when there is no such file; every build of a program must therefore agree.
# NAME.sources lists further translation units, relative to tests/dos, to link
# with it, and NAME.flags further compiler arguments, one per line.

foreach(required DDC DEMU SOURCE_DIR WORK_DIR)
	if(NOT DEFINED ${required})
		message(FATAL_ERROR "run_dos_tests.cmake needs -D${required}=...")
	endif()
endforeach()
if(NOT EXISTS "${DEMU}")
	if(REQUIRE_DEMU)
		message(FATAL_ERROR "DOS execution tests require demu at '${DEMU}'")
	endif()
	message(STATUS "DOS execution tests skipped: no demu at '${DEMU}'. Build libdos beside ddc, or configure "
	               "ddc with -DDDC_DEMU=<demu>.")
	return()
endif()

file(MAKE_DIRECTORY "${WORK_DIR}")
set(test_dir "${SOURCE_DIR}/tests/dos")
file(GLOB sources "${test_dir}/*.c")
list(SORT sources)
list(APPEND sources "${SOURCE_DIR}/examples/hello.c")
if(DEFINED PROGRAMS AND NOT PROGRAMS STREQUAL "")
	string(REPLACE "," ";" wanted "${PROGRAMS}")
	set(selected "")
	foreach(name IN LISTS wanted)
		if(name STREQUAL "hello")
			list(APPEND selected "${SOURCE_DIR}/examples/hello.c")
		elseif(EXISTS "${test_dir}/${name}.c")
			list(APPEND selected "${test_dir}/${name}.c")
		else()
			message(FATAL_ERROR "Unknown DOS execution test: ${name}")
		endif()
	endforeach()
	set(sources "${selected}")
endif()

set(passed 0)
set(failed 0)
foreach(source IN LISTS sources)
	get_filename_component(name "${source}" NAME_WE)
	get_filename_component(source_dir "${source}" DIRECTORY)
	set(expected "ok\n")
	if(EXISTS "${source_dir}/${name}.expected")
		file(READ "${source_dir}/${name}.expected" expected)
		string(REPLACE "\r\n" "\n" expected "${expected}")
	endif()
	set(units "${source}")
	if(EXISTS "${test_dir}/${name}.sources")
		file(STRINGS "${test_dir}/${name}.sources" extra)
		foreach(unit IN LISTS extra)
			string(STRIP "${unit}" unit)
			if(NOT unit STREQUAL "")
				list(APPEND units "${test_dir}/${unit}")
			endif()
		endforeach()
	endif()
	set(flags "")
	if(EXISTS "${test_dir}/${name}.flags")
		file(STRINGS "${test_dir}/${name}.flags" lines)
		foreach(line IN LISTS lines)
			string(STRIP "${line}" line)
			if(NOT line STREQUAL "")
				list(APPEND flags "${line}")
			endif()
		endforeach()
	endif()

	set(broken FALSE)
	foreach(cpu 8086 386)
		if(cpu STREQUAL "8086")
			set(emulated 8086-strict)
		else()
			set(emulated 386)
		endif()
		foreach(level -O0 -O2)
			set(ext ".com")
			if("--format=exe" IN_LIST flags)
				set(ext ".exe")
			endif()
			set(image "${WORK_DIR}/${name}-${cpu}${level}${ext}")
			file(REMOVE "${image}")
			execute_process(
				COMMAND "${DDC}" --target=dos --cpu=${cpu} ${level} -I "${test_dir}/include" ${flags} ${units} -o "${image}"
				RESULT_VARIABLE status
				OUTPUT_VARIABLE output
				ERROR_VARIABLE output)
			if(NOT status EQUAL 0)
				message(SEND_ERROR "${name} ${cpu} ${level}: compilation failed (${status})\n${output}")
				set(broken TRUE)
				break()
			endif()
			execute_process(
				COMMAND "${DEMU}" -r "${WORK_DIR}" -cpu ${emulated} "${image}"
				WORKING_DIRECTORY "${WORK_DIR}"
				TIMEOUT 60
				RESULT_VARIABLE status
				OUTPUT_VARIABLE output
				ERROR_VARIABLE errors)
			string(REPLACE "\r\n" "\n" output "${output}")
			if(NOT status EQUAL 0)
				message(SEND_ERROR "${name} ${cpu} ${level}: exited with ${status}\n${output}${errors}")
				set(broken TRUE)
				break()
			endif()
			if(NOT output STREQUAL expected)
				message(SEND_ERROR
					"${name} ${cpu} ${level}: output mismatch\n--- expected ---\n${expected}\n--- actual ---\n${output}")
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
	else()
		math(EXPR passed "${passed} + 1")
	endif()
endforeach()

message(STATUS "DOS execution tests: ${passed} passed, ${failed} failed")
if(failed GREATER 0)
	message(FATAL_ERROR "${failed} DOS execution test(s) failed")
endif()
