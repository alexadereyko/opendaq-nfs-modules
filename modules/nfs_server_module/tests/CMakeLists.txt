set(MODULE_NAME nfs_server_module)
set(TEST_APP test_${MODULE_NAME})

add_executable(${TEST_APP} test_nfs_server_module.cpp)
target_link_libraries(${TEST_APP} PRIVATE gtest gtest_main daq::opendaq daq::daq_nfs daq::${MODULE_NAME})
target_compile_definitions(${TEST_APP} PRIVATE CORE_MODULES_DIR="${OPENDAQ_MODULES_DIR}"
                                               NFS_MODULE_DIR="$<TARGET_FILE_DIR:${MODULE_NAME}>")
add_test(NAME ${TEST_APP} COMMAND ${TEST_APP})
