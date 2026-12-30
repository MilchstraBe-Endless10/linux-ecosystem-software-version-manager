cmake_minimum_required(VERSION 3.16)
project(uv_adapter LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core)

enable_testing()
if (NOT TARGET core_model)
    add_subdirectory(../model core-model)
endif()

add_library(uv_adapter STATIC uv_adapter.cpp)
target_compile_features(uv_adapter PUBLIC cxx_std_17)
target_include_directories(uv_adapter PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../model
)
target_link_libraries(uv_adapter PUBLIC core_model Qt6::Core)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(uv_adapter PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(uv_adapter_tests tests.cpp)
target_link_libraries(uv_adapter_tests PRIVATE uv_adapter)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(uv_adapter_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME uv_adapter_tests COMMAND uv_adapter_tests)
