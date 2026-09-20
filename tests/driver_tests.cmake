cmake_minimum_required(VERSION 3.24)

# The win64 driver's printing modes: --emit-ast lists the declarations and --emit-ir prints the IR, each to standard
# output, and neither writes a file.
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(source "${WORK_DIR}/main.c")
file(WRITE "${source}" "int value;\nint main(void) { return value; }\n")

function(run_ddc expected pattern)
	execute_process(COMMAND "${DDC}" ${ARGN} WORKING_DIRECTORY "${WORK_DIR}"
		RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors)
	if(NOT status STREQUAL "${expected}" OR NOT "${output}${errors}" MATCHES "${pattern}")
		message(FATAL_ERROR "${ARGN}: expected ${expected} and '${pattern}', got ${status}\n${output}${errors}")
	endif()
endfunction()

run_ddc(0 "object value : int.*function main : " --emit-ast main.c)
run_ddc(0 "func main" --emit-ir main.c)
run_ddc(0 "function main : .*func main" --emit-ast --emit-ir main.c)
run_ddc(2 "multiple inputs" --emit-ast main.c main.c -o main.exe)
run_ddc(2 "requires linking" --emit-ast main.obj)

file(GLOB made "${WORK_DIR}/*")
if(NOT made STREQUAL "${source}")
	message(FATAL_ERROR "A printing mode wrote files: ${made}")
endif()
