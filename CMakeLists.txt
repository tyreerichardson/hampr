cmake_minimum_required(VERSION 3.15)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

project(Hampr VERSION 0.3.0 LANGUAGES CXX)

include(GNUInstallDirs)

add_executable(hampr 
	src/main.cpp
	src/client.cpp
	src/config.cpp
	src/daemon_start.cpp
	src/task_request.cpp
	src/ipc.cpp
)

target_include_directories(hampr PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/include
)

add_executable(hamprd 
	src/daemon.cpp
	src/executor.cpp
	src/task_request.cpp
	src/config.cpp
	src/ipc.cpp
	src/control.cpp
)

target_include_directories(hamprd PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/include
)

find_package(Threads REQUIRED)
target_link_libraries(hampr PRIVATE Threads::Threads)
target_link_libraries(hamprd PRIVATE Threads::Threads)

target_compile_definitions(hampr PRIVATE HAMPR_VERSION="${PROJECT_VERSION}")

set_target_properties(hampr PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)

include(CTest)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

install(TARGETS hampr hamprd
	RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(FILES README.md CHANGELOG.md LICENSE
	DESTINATION ${CMAKE_INSTALL_DATADIR}/hampr
)

install(FILES docs/DAEMON_STARTUP.md
	DESTINATION ${CMAKE_INSTALL_DATADIR}/hampr/docs
)

install(FILES examples/config.hampr
	DESTINATION ${CMAKE_INSTALL_DATADIR}/hampr/examples
)

if(APPLE)
	set(hampr_platform macos)
	if(CMAKE_OSX_ARCHITECTURES)
		string(REPLACE ";" "-" hampr_arch "${CMAKE_OSX_ARCHITECTURES}")
	else()
		set(hampr_arch "${CMAKE_SYSTEM_PROCESSOR}")
	endif()
else()
	string(TOLOWER "${CMAKE_SYSTEM_NAME}" hampr_platform)
	set(hampr_arch "${CMAKE_SYSTEM_PROCESSOR}")
endif()

set(CPACK_GENERATOR "TGZ")
set(CPACK_PACKAGE_NAME "hampr")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "hampr-${PROJECT_VERSION}-${hampr_platform}-${hampr_arch}")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
include(CPack)
