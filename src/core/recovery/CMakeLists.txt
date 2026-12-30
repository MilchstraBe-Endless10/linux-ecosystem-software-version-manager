cmake_minimum_required(VERSION 3.16)
project(recovery_diagnostics LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core)

enable_testing()

add_library(recovery_diagnostics STATIC recovery_diagnostics.cpp)
target_compile_features(recovery_diagnostics PUBLIC cxx_std_17)
target_include_directories(recovery_diagnostics PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(recovery_diagnostics PUBLIC Qt6::Core)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(recovery_diagnostics PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(recovery_diagnostics_tests recovery_diagnostics_tests.cpp)
target_link_libraries(recovery_diagnostics_tests PRIVATE recovery_diagnostics)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(recovery_diagnostics_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME recovery_diagnostics_tests COMMAND recovery_diagnostics_tests)
