cmake_minimum_required(VERSION 3.16)
project(flatpak_readonly_001 LANGUAGES CXX)

enable_testing()
add_subdirectory(../../core-model-001 core-model-001)

add_library(flatpak_adapter STATIC flatpak_adapter.cpp)
target_compile_features(flatpak_adapter PUBLIC cxx_std_17)
target_include_directories(flatpak_adapter PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../core-model-001
    ${CMAKE_CURRENT_SOURCE_DIR}/../../version-id-001
)
target_link_libraries(flatpak_adapter PUBLIC core_model)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(flatpak_adapter PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(flatpak_readonly_tests tests.cpp)
target_link_libraries(flatpak_readonly_tests PRIVATE flatpak_adapter)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(flatpak_readonly_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME flatpak_readonly_tests COMMAND flatpak_readonly_tests)