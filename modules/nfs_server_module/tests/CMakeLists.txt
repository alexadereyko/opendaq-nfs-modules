set(MODULE_NAME nfs_server_module)
set(TEST_APP test_${MODULE_NAME})

# A module exports its entry points only, so the classes under test are compiled in
set(SOURCES component_nodes property_nodes sample_logs signal_source table_source text_format)
list(TRANSFORM SOURCES PREPEND ../src/)
list(TRANSFORM SOURCES APPEND .cpp)

add_executable(${TEST_APP} test_nfs_server_module.cpp ${SOURCES})
target_include_directories(${TEST_APP} PRIVATE ../include)
target_link_libraries(${TEST_APP} PRIVATE gtest gtest_main daq::opendaq daq::daq_nfs)
target_compile_definitions(${TEST_APP} PRIVATE CORE_MODULES_DIR="${OPENDAQ_MODULES_DIR}"
                                               NFS_MODULE_DIR="$<TARGET_FILE_DIR:${MODULE_NAME}>")
add_dependencies(${TEST_APP} ${MODULE_NAME})
add_test(NAME ${TEST_APP} COMMAND ${TEST_APP})
