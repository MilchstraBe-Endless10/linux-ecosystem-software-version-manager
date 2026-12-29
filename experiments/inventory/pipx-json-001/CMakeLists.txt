cmake_minimum_required(VERSION 3.16)
project(pipx_json_001 LANGUAGES CXX)

enable_testing()
add_subdirectory(../../core-model-001 core-model-001)

find_package(Qt6 6.2 REQUIRED COMPONENTS Core)

add_library(pipx_adapter STATIC pipx_adapter.cpp)
target_compile_features(pipx_adapter PUBLIC cxx_std_17)
target_include_directories(pipx_adapter PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../core-model-001
    ${CMAKE_CURRENT_SOURCE_DIR}/../../version-id-001
)
target_link_libraries(pipx_adapter PUBLIC core_model Qt6::Core)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pipx_adapter PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(pipx_json_tests tests.cpp)
target_link_libraries(pipx_json_tests PRIVATE pipx_adapter)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pipx_json_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME pipx_json_tests COMMAND pipx_json_tests)

add_executable(pipx_qt_integration_tests pipx_qt_integration_tests.cpp)
target_link_libraries(pipx_qt_integration_tests PRIVATE pipx_adapter qt_software_list_model)
target_compile_features(pipx_qt_integration_tests PRIVATE cxx_std_17)
target_include_directories(pipx_qt_integration_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../core-model-001
    ${CMAKE_CURRENT_SOURCE_DIR}/../../version-id-001
)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pipx_qt_integration_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME pipx_qt_integration_tests COMMAND pipx_qt_integration_tests)