cmake_minimum_required(VERSION 3.20)
project(ftp_client LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(ftp_client INTERFACE)
add_library(ftp_client::ftp_client ALIAS ftp_client)

target_include_directories(ftp_client INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

if (MSVC)
  target_compile_options(ftp_client INTERFACE /W4 /permissive-)
else()
  target_compile_options(ftp_client INTERFACE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
enable_testing()

add_executable(ftp_client_basic_test tests/test_basic.cpp)
target_link_libraries(ftp_client_basic_test PRIVATE ftp_client::ftp_client)
add_test(NAME ftp_client.basic COMMAND ftp_client_basic_test)
