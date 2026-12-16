execute_process(
	COMMAND "${hampr}" --version
	RESULT_VARIABLE result
	OUTPUT_VARIABLE output
	OUTPUT_STRIP_TRAILING_WHITESPACE
)

if(NOT result STREQUAL "0" OR NOT output STREQUAL "hampr ${version}")
	message(FATAL_ERROR "Expected 'hampr ${version}' and exit 0, got '${output}' and '${result}'")
endif()
