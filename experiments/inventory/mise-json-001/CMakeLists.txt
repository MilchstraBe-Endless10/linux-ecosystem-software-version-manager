cmake_minimum_required(VERSION 3.16)
project(mise_json_001 LANGUAGES CXX)

enable_testing()
add_subdirectory(../../core-model-001 core-model-001)

find_package(Qt6 6.2 REQUIRED COMPONENTS Core)

add_library(mise_adapter STATIC mise_adapter.cpp)
target_compile_features(mise_adapter PUBLIC cxx_std_17)
target_include_directories(mise_adapter PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../core-model-001
    ${CMAKE_CURRENT_SOURCE_DIR}/../../version-id-001
)
target_link_libraries(mise_adapter PUBLIC core_model Qt6::Core)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(mise_adapter PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(mise_json_tests tests.cpp)
target_link_libraries(mise_json_tests PRIVATE mise_adapter)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(mise_json_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME mise_json_tests COMMAND mise_json_tests)