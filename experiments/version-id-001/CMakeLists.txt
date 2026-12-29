cmake_minimum_required(VERSION 3.10)
project(version_id_001 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(version_id STATIC version_id.cpp)
target_include_directories(version_id PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

enable_testing()

add_executable(version_id_tests tests.cpp)
target_link_libraries(version_id_tests PRIVATE version_id)

add_test(NAME version_id_tests COMMAND version_id_tests)