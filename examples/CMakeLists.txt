add_executable(nfs_server_app nfs_server_app.cpp)
target_link_libraries(nfs_server_app PRIVATE daq::opendaq)
target_compile_definitions(nfs_server_app PRIVATE CORE_MODULES_DIR="${OPENDAQ_MODULES_DIR}"
                                                  NFS_MODULE_DIR="$<TARGET_FILE_DIR:nfs_server_module>")
add_dependencies(nfs_server_app nfs_server_module)
