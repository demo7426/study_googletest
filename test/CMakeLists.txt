# Note: CMake support is community-based. The maintainers do not use CMake
# internally.

cmake_minimum_required(VERSION 3.16)

project(googletest_test)

set(CMAKE_CXX_STANDARD 17)

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/include/tcp_socket)
link_directories(${CMAKE_CURRENT_SOURCE_DIR}/lib)

add_executable(googletest_test 
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tcp_socket/tcp_socket.cpp 
  ${CMAKE_CURRENT_SOURCE_DIR}/src/test.cpp 
  ${CMAKE_CURRENT_SOURCE_DIR}/src/test_unittest.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp )

target_link_libraries(googletest_test libgmock_main.a libgmock.a libgtest_main.a libgtest.a ws2_32)

