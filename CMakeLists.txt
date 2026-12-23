cmake_minimum_required(VERSION 3.25)

set(REPO_NAME NfsModule)
set(REPO_OPTION_PREFIX DAQMODULES_NFS)

list(APPEND CMAKE_MESSAGE_CONTEXT ${REPO_NAME})
add_subdirectory(cmake)

# Names the install components of the module: openDAQ_nfs_server_module_Runtime / _Development
set(SDK_NAME openDAQ)

opendaq_read_file_contents("${CMAKE_CURRENT_LIST_DIR}/module_version" module_version)
opendaq_get_version_major_minor_patch("${module_version}" ${REPO_OPTION_PREFIX}_VERSION)

project(${REPO_NAME} VERSION ${${REPO_OPTION_PREFIX}_VERSION} LANGUAGES CXX)

if (WIN32)
    message(FATAL_ERROR "${REPO_NAME} uses POSIX sockets and supports Linux and macOS only")
endif()

opendaq_common_early_setup()
opendaq_setup_common_build_options()
opendaq_setup_project_specific_build_options(${REPO_OPTION_PREFIX})
option(${REPO_OPTION_PREFIX}_ENABLE_TESTS "Enable ${REPO_NAME} testing" ${PROJECT_IS_TOP_LEVEL})
set(${REPO_OPTION_PREFIX}_SANITIZER "" CACHE STRING "Build with a sanitizer: address or thread")

opendaq_common_compile_targets_settings()
opendaq_setup_compiler_flags(${REPO_OPTION_PREFIX})

if (${REPO_OPTION_PREFIX}_SANITIZER)
    # With -O2 -g the debug information of one openDAQ source takes GCC minutes, hence the last three options
    add_compile_options(-fsanitize=${${REPO_OPTION_PREFIX}_SANITIZER} -fno-omit-frame-pointer -O1 -g1 -fno-var-tracking)
    add_link_options(-fsanitize=${${REPO_OPTION_PREFIX}_SANITIZER})
endif()

if (NOT TARGET daq::opendaq)
    # The core comes as a package of the commit in opendaq_ref; the project does not build it
    find_package(openDAQ REQUIRED GLOBAL)
endif()

if (${REPO_OPTION_PREFIX}_ENABLE_TESTS)
    enable_testing()
    opendaq_set_cmake_mode(ANCIENT)  # gtest uses include_directories()
    opendaq_module_setup_gtest(1.12.1)
    opendaq_set_cmake_mode(MODERN)
endif()

add_subdirectory(shared/libraries/nfs)
add_subdirectory(modules/nfs_server_module)

if (PROJECT_IS_TOP_LEVEL)
    add_subdirectory(examples)
    include(cmake/Packing.cmake)
endif()
