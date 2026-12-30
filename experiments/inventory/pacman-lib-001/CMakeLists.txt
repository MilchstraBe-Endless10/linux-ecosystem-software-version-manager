cmake_minimum_required(VERSION 3.16)
project(pacman_lib_001 LANGUAGES CXX)

enable_testing()
add_subdirectory(../../core-model-001 core-model-001)

find_package(PkgConfig REQUIRED)
pkg_check_modules(ALPM REQUIRED IMPORTED_TARGET libalpm)

find_package(Qt6 6.2 REQUIRED COMPONENTS Core)

add_library(pacman_adapter STATIC pacman_adapter.cpp)
target_compile_features(pacman_adapter PUBLIC cxx_std_17)
target_include_directories(pacman_adapter PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../core-model-001
    ${CMAKE_CURRENT_SOURCE_DIR}/../../version-id-001
)
target_link_libraries(pacman_adapter PUBLIC core_model PkgConfig::ALPM)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pacman_adapter PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(pacman_lib_tests tests.cpp)
target_link_libraries(pacman_lib_tests PRIVATE pacman_adapter qt_software_list_model)
target_include_directories(pacman_lib_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../core-model-001
)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pacman_lib_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME pacman_lib_tests COMMAND pacman_lib_tests)