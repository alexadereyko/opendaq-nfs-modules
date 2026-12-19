set(LIB_NAME nfs_server_module)
set(HEADERS_DIR ../include/nfs_server_module)

add_library(${LIB_NAME} SHARED
    ${HEADERS_DIR}/common.h
    ${HEADERS_DIR}/module_dll.h
    ${HEADERS_DIR}/nfs_server_module_impl.h
    ${HEADERS_DIR}/nfs_server_impl.h
    ${HEADERS_DIR}/component_nodes.h
    ${HEADERS_DIR}/property_nodes.h
    ${HEADERS_DIR}/sample_logs.h
    ${HEADERS_DIR}/signal_source.h
    ${HEADERS_DIR}/table_source.h
    ${HEADERS_DIR}/text_format.h
    module_dll.cpp
    nfs_server_module_impl.cpp
    nfs_server_impl.cpp
    component_nodes.cpp
    property_nodes.cpp
    sample_logs.cpp
    signal_source.cpp
    table_source.cpp
    text_format.cpp
)
add_library(daq::${LIB_NAME} ALIAS ${LIB_NAME})

target_link_libraries(${LIB_NAME} PUBLIC daq::opendaq
                                  PRIVATE daq::daq_nfs)
target_include_directories(${LIB_NAME} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../include
                                              ${CMAKE_CURRENT_BINARY_DIR}/../include)

opendaq_set_module_properties(${LIB_NAME} ${PROJECT_VERSION_MAJOR})
opendaq_generate_version_header(${LIB_NAME})
