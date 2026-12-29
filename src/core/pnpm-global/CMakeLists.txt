cmake_minimum_required(VERSION 3.16)
project(pnpm_global_adapter LANGUAGES CXX)

find_package(Qt6 6.2 REQUIRED COMPONENTS Core)

enable_testing()
if (NOT TARGET core_model)
    add_subdirectory(../model core-model)
endif()

add_library(pnpm_global_adapter STATIC pnpm_global_adapter.cpp)
target_compile_features(pnpm_global_adapter PUBLIC cxx_std_17)
target_include_directories(pnpm_global_adapter PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../model
)
target_link_libraries(pnpm_global_adapter PUBLIC core_model Qt6::Core)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pnpm_global_adapter PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(pnpm_global_adapter_tests tests.cpp)
target_link_libraries(pnpm_global_adapter_tests PRIVATE pnpm_global_adapter)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pnpm_global_adapter_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME pnpm_global_adapter_tests COMMAND pnpm_global_adapter_tests)
