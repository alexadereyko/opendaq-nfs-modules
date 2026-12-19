set(TEST_APP test_nfs)

add_executable(${TEST_APP} test_xdr.cpp test_rpc_server.cpp test_nfs_program.cpp)
target_link_libraries(${TEST_APP} PRIVATE daq::daq_nfs gtest gtest_main)
add_test(NAME ${TEST_APP} COMMAND ${TEST_APP})

# Serves a tree in memory, for trying the protocol with a kernel client
add_executable(nfs_demo_server demo_server.cpp)
target_link_libraries(nfs_demo_server PRIVATE daq::daq_nfs)
