cmake_minimum_required(VERSION 3.16)
project(auto_update_whitelist LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core)

enable_testing()

add_library(auto_update_whitelist STATIC auto_update_whitelist.cpp)
target_compile_features(auto_update_whitelist PUBLIC cxx_std_17)
target_include_directories(auto_update_whitelist PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(auto_update_whitelist PUBLIC Qt6::Core)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(auto_update_whitelist PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(auto_update_whitelist_tests auto_update_whitelist_tests.cpp)
target_link_libraries(auto_update_whitelist_tests PRIVATE auto_update_whitelist)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(auto_update_whitelist_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME auto_update_whitelist_tests COMMAND auto_update_whitelist_tests)
