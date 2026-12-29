cmake_minimum_required(VERSION 3.16)
project(core_model_001 LANGUAGES CXX)

set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.2 REQUIRED COMPONENTS Core)

enable_testing()
add_subdirectory(../version-id-001 version-id-001)

add_library(core_model STATIC core_model.cpp)
target_compile_features(core_model PUBLIC cxx_std_17)
target_include_directories(core_model PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../version-id-001
)
target_link_libraries(core_model PUBLIC version_id)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(core_model PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_library(qt_software_list_model STATIC
    qt_software_list_model.cpp
    qt_software_list_model.hpp
)
target_compile_features(qt_software_list_model PUBLIC cxx_std_17)
target_include_directories(qt_software_list_model PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../version-id-001
)
target_link_libraries(qt_software_list_model PUBLIC core_model Qt6::Core)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(qt_software_list_model PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(core_model_tests tests.cpp)
target_link_libraries(core_model_tests PRIVATE core_model)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(core_model_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME core_model_tests COMMAND core_model_tests)

add_executable(qt_model_tests qt_model_tests.cpp)
target_link_libraries(qt_model_tests PRIVATE qt_software_list_model)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(qt_model_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_executable(flatpak_qt_integration_tests
    flatpak_qt_integration_tests.cpp
    ../inventory/read-only-001/flatpak_adapter.cpp
)
target_link_libraries(flatpak_qt_integration_tests PRIVATE qt_software_list_model)
target_compile_features(flatpak_qt_integration_tests PRIVATE cxx_std_17)
target_include_directories(flatpak_qt_integration_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../version-id-001
    ${CMAKE_CURRENT_SOURCE_DIR}/../inventory/read-only-001
)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(flatpak_qt_integration_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME qt_model_tests COMMAND qt_model_tests)
add_test(NAME flatpak_qt_integration_tests COMMAND flatpak_qt_integration_tests)
