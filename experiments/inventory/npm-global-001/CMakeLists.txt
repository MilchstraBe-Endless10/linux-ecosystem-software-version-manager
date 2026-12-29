cmake_minimum_required(VERSION 3.16)
project(npm_global_001 LANGUAGES CXX)

enable_testing()
add_subdirectory(../../core-model-001 core-model-001)

find_package(Qt6 6.2 REQUIRED COMPONENTS Core)

add_library(npm_adapter STATIC npm_adapter.cpp)
target_compile_features(npm_adapter PUBLIC cxx_std_17)
target_include_directories(npm_adapter PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../core-model-001
    ${CMAKE_CURRENT_SOURCE_DIR}/../../version-id-001
)
target_link_libraries(npm_adapter PUBLIC core_model Qt6::Core)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(npm_adapter PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(npm_global_tests tests.cpp)
target_link_libraries(npm_global_tests PRIVATE npm_adapter)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(npm_global_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME npm_global_tests COMMAND npm_global_tests)

add_executable(npm_qt_integration_tests npm_qt_integration_tests.cpp)
target_link_libraries(npm_qt_integration_tests PRIVATE npm_adapter qt_software_list_model)
target_compile_features(npm_qt_integration_tests PRIVATE cxx_std_17)
target_include_directories(npm_qt_integration_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../core-model-001
    ${CMAKE_CURRENT_SOURCE_DIR}/../../version-id-001
)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(npm_qt_integration_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME npm_qt_integration_tests COMMAND npm_qt_integration_tests)