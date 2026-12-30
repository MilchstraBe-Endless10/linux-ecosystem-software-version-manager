cmake_minimum_required(VERSION 3.16)
project(rpm_inventory_adapter LANGUAGES CXX)

find_package(Qt6 6.2 REQUIRED COMPONENTS Core)

enable_testing()
if (NOT TARGET core_model)
    add_subdirectory(../model core-model)
endif()

add_library(rpm_inventory_adapter STATIC rpm_inventory_adapter.cpp)
target_compile_features(rpm_inventory_adapter PUBLIC cxx_std_17)
target_include_directories(rpm_inventory_adapter PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../model
)
target_link_libraries(rpm_inventory_adapter PUBLIC core_model Qt6::Core)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(rpm_inventory_adapter PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(rpm_inventory_adapter_tests tests.cpp)
target_link_libraries(rpm_inventory_adapter_tests PRIVATE rpm_inventory_adapter)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(rpm_inventory_adapter_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME rpm_inventory_adapter_tests COMMAND rpm_inventory_adapter_tests)
