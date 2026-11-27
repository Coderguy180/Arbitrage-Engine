cmake_minimum_required(VERSION 3.20)
project(nse_parity_engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)   # lets clangd in VS Code understand the project

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_library(arb_core INTERFACE)
target_include_directories(arb_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)

add_executable(parity_engine src/main.cpp)
target_link_libraries(parity_engine PRIVATE arb_core)
target_compile_options(parity_engine PRIVATE -Wall -Wextra -Wpedantic)

enable_testing()
add_executable(arb_tests tests/test_engine.cpp)
target_link_libraries(arb_tests PRIVATE arb_core)
target_compile_options(arb_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME arb_tests COMMAND arb_tests)
