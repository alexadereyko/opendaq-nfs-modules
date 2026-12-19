set(LIB_NAME daq_nfs)

find_package(Threads REQUIRED)

add_library(${LIB_NAME} STATIC
    include/nfs/vfs.h
    include/nfs/xdr.h
    include/nfs/rpc_server.h
    include/nfs/inode_table.h
    include/nfs/mount_program.h
    include/nfs/nfs_program.h
    include/nfs/tree_lock.h
    src/vfs.cpp
    src/xdr.cpp
    src/rpc_server.cpp
    src/inode_table.cpp
    src/mount_program.cpp
    src/nfs_program.cpp
)
add_library(daq::${LIB_NAME} ALIAS ${LIB_NAME})

target_include_directories(${LIB_NAME} PUBLIC include)
target_link_libraries(${LIB_NAME} PUBLIC Threads::Threads)
set_target_properties(${LIB_NAME} PROPERTIES POSITION_INDEPENDENT_CODE ON)

if (${REPO_OPTION_PREFIX}_ENABLE_TESTS)
    add_subdirectory(tests)
endif()
