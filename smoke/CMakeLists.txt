cmake_minimum_required(VERSION 3.25)
project(daqfs_smoke LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
find_package(openDAQ REQUIRED)

add_executable(smoke main.cpp)
target_link_libraries(smoke PRIVATE daq::opendaq)
