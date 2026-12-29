cmake_minimum_required(VERSION 3.16)
project(npm_global_adapter LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Network)

enable_testing()
if (NOT TARGET core_model)
    add_subdirectory(../model core-model)
endif()

add_library(npm_global_adapter STATIC
    npm_global_adapter.cpp
    npm_query_authorization_store.cpp
    npm_query_authorization_store.hpp
)
set_target_properties(npm_global_adapter PROPERTIES AUTOMOC ON)
target_compile_features(npm_global_adapter PUBLIC cxx_std_17)
target_include_directories(npm_global_adapter PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../model
)
target_link_libraries(npm_global_adapter PUBLIC core_model Qt6::Core Qt6::Network)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(npm_global_adapter PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(npm_global_adapter_tests tests.cpp)
target_link_libraries(npm_global_adapter_tests PRIVATE npm_global_adapter)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(npm_global_adapter_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME npm_global_adapter_tests COMMAND npm_global_adapter_tests)
