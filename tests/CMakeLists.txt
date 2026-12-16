add_test(
	NAME hampr_cli_no_args
	COMMAND $<TARGET_FILE:hampr>
)

set_tests_properties(
	hampr_cli_no_args
	PROPERTIES WILL_FAIL TRUE
)

add_test(
	NAME hampr_cli_invalid_daemon_command
	COMMAND $<TARGET_FILE:test_daemon> $<TARGET_FILE:hamprd_test> invalid_cli $<TARGET_FILE:hampr_test>
)

##### EXECUTABLES #####
add_executable(test_config
	test_config.cpp
	${PROJECT_SOURCE_DIR}/src/config.cpp
)

add_executable(test_client
	test_client.cpp
	${PROJECT_SOURCE_DIR}/src/client.cpp
	${PROJECT_SOURCE_DIR}/src/config.cpp
	${PROJECT_SOURCE_DIR}/src/daemon_start.cpp
	${PROJECT_SOURCE_DIR}/src/ipc.cpp
	${PROJECT_SOURCE_DIR}/src/task_request.cpp
)

add_executable(test_control
	test_control.cpp
	${PROJECT_SOURCE_DIR}/src/control.cpp
	${PROJECT_SOURCE_DIR}/src/ipc.cpp
	${PROJECT_SOURCE_DIR}/src/config.cpp
)

add_executable(test_protocol
	test_protocol.cpp
	${PROJECT_SOURCE_DIR}/src/ipc.cpp
	${PROJECT_SOURCE_DIR}/src/task_request.cpp
)

add_executable(test_executor
	test_executor.cpp
	${PROJECT_SOURCE_DIR}/src/executor.cpp
)

add_executable(test_daemon
	test_daemon.cpp
	${PROJECT_SOURCE_DIR}/src/ipc.cpp
	${PROJECT_SOURCE_DIR}/src/task_request.cpp
)

# Build the CLI and daemon with private socket paths for the integration tests.
add_executable(hamprd_test
	${PROJECT_SOURCE_DIR}/src/daemon.cpp
	${PROJECT_SOURCE_DIR}/src/executor.cpp
	${PROJECT_SOURCE_DIR}/src/task_request.cpp
	${PROJECT_SOURCE_DIR}/src/config.cpp
	${PROJECT_SOURCE_DIR}/src/ipc.cpp
	${PROJECT_SOURCE_DIR}/src/control.cpp
)

add_executable(hampr_test
	${PROJECT_SOURCE_DIR}/src/main.cpp
	${PROJECT_SOURCE_DIR}/src/client.cpp
	${PROJECT_SOURCE_DIR}/src/config.cpp
	${PROJECT_SOURCE_DIR}/src/daemon_start.cpp
	${PROJECT_SOURCE_DIR}/src/task_request.cpp
	${PROJECT_SOURCE_DIR}/src/ipc.cpp
)

target_compile_definitions(hamprd_test PRIVATE HAMPR_TEST_SOCKET)
target_compile_definitions(hampr_test PRIVATE HAMPR_TEST_SOCKET HAMPR_VERSION="${PROJECT_VERSION}")
add_dependencies(test_daemon hamprd_test hampr_test)

##### TESTS #####
##### test_config #####
set(fixtures ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)
add_test(NAME config_valid_task COMMAND $<TARGET_FILE:test_config> valid "${fixtures}")
add_test(NAME config_invalid_task COMMAND $<TARGET_FILE:test_config> invalid "${fixtures}")
add_test(NAME config_missing_file COMMAND $<TARGET_FILE:test_config> missing "${fixtures}")

##### test_client #####
add_test(NAME client_valid_send_command COMMAND $<TARGET_FILE:test_client> valid)
add_test(NAME client_invalid_send_command COMMAND $<TARGET_FILE:test_client> invalid)
add_test(NAME client_disconnected_response COMMAND $<TARGET_FILE:test_client> disconnect)

##### test_control #####
add_test(NAME handle_daemon_shutdown COMMAND $<TARGET_FILE:test_control> daemon_shutdown)
add_test(NAME handle_daemon_status COMMAND $<TARGET_FILE:test_control> daemon_status)
add_test(NAME handle_queue_status COMMAND $<TARGET_FILE:test_control> queue_status)
add_test(NAME handle_queue_shutdown COMMAND $<TARGET_FILE:test_control> queue_invalid)

##### test_protocol #####
add_test(NAME ipc_framing COMMAND $<TARGET_FILE:test_protocol> framing)
add_test(NAME ipc_invalid_frames COMMAND $<TARGET_FILE:test_protocol> errors)
add_test(NAME request_serialization COMMAND $<TARGET_FILE:test_protocol> requests)

##### test_executor #####
add_test(NAME task_execution COMMAND $<TARGET_FILE:test_executor>)

##### test_daemon #####
add_test(NAME daemon_request_recovery COMMAND $<TARGET_FILE:test_daemon> $<TARGET_FILE:hamprd_test> recovery)
add_test(NAME daemon_fifo_graceful_shutdown COMMAND $<TARGET_FILE:test_daemon> $<TARGET_FILE:hamprd_test> fifo)
add_test(NAME daemon_stale_socket COMMAND $<TARGET_FILE:test_daemon> $<TARGET_FILE:hamprd_test> stale)
add_test(NAME daemon_task_autostart COMMAND $<TARGET_FILE:test_daemon> $<TARGET_FILE:hamprd_test> autostart $<TARGET_FILE:hampr_test>)
add_test(NAME daemon_explicit_start COMMAND $<TARGET_FILE:test_daemon> $<TARGET_FILE:hamprd_test> explicit_start $<TARGET_FILE:hampr_test>)
add_test(NAME daemon_startup_failure COMMAND $<TARGET_FILE:test_daemon> $<TARGET_FILE:hamprd_test> startup_failure $<TARGET_FILE:hampr_test>)
add_test(NAME daemon_no_start_while_draining COMMAND $<TARGET_FILE:test_daemon> $<TARGET_FILE:hamprd_test> draining $<TARGET_FILE:hampr_test>)
add_test(NAME cli_version COMMAND ${CMAKE_COMMAND} -Dhampr=$<TARGET_FILE:hampr>
	-Dversion=${PROJECT_VERSION} -P "${CMAKE_CURRENT_SOURCE_DIR}/check_version.cmake"
)

get_property(hampr_tests DIRECTORY PROPERTY TESTS)
set_tests_properties(
	${hampr_tests}
	PROPERTIES TIMEOUT 15
)

##### TARGET DIRECTORIES #####
target_include_directories(test_config PRIVATE
	${PROJECT_SOURCE_DIR}/include
	helpers
)

target_include_directories(test_client PRIVATE
	${PROJECT_SOURCE_DIR}/include
	helpers
)

target_include_directories(test_control PRIVATE
	${PROJECT_SOURCE_DIR}/include
	helpers
)

target_include_directories(test_protocol PRIVATE
	${PROJECT_SOURCE_DIR}/include
	helpers
)

target_include_directories(test_executor PRIVATE
	${PROJECT_SOURCE_DIR}/include
	helpers
)

target_include_directories(test_daemon PRIVATE
	${PROJECT_SOURCE_DIR}/include
	helpers
)

target_include_directories(hamprd_test PRIVATE
	${PROJECT_SOURCE_DIR}/include
	helpers
)

target_include_directories(hampr_test PRIVATE
	${PROJECT_SOURCE_DIR}/include
	helpers
)

##### TARGET LIBRARIES #####
target_link_libraries(test_config PRIVATE Threads::Threads)
target_link_libraries(test_client PRIVATE Threads::Threads)
target_link_libraries(test_control PRIVATE Threads::Threads)
target_link_libraries(test_protocol PRIVATE Threads::Threads)
target_link_libraries(test_executor PRIVATE Threads::Threads)
target_link_libraries(test_daemon PRIVATE Threads::Threads)
target_link_libraries(hamprd_test PRIVATE Threads::Threads)
target_link_libraries(hampr_test PRIVATE Threads::Threads)
