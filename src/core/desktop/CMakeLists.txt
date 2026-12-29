cmake_minimum_required(VERSION 3.16)
project(desktop_update_source LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core)

enable_testing()
if (NOT TARGET core_model)
    add_subdirectory(../model core-model)
endif()

add_library(desktop_update_source STATIC desktop_update_source.cpp)
target_compile_features(desktop_update_source PUBLIC cxx_std_17)
target_include_directories(desktop_update_source PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../model
)
target_link_libraries(desktop_update_source PUBLIC core_model Qt6::Core)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(desktop_update_source PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(desktop_update_source_tests desktop_update_source_tests.cpp)
target_link_libraries(desktop_update_source_tests PRIVATE desktop_update_source)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(desktop_update_source_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME desktop_update_source_tests COMMAND desktop_update_source_tests)
