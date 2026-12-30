cmake_minimum_required(VERSION 3.21)
project(gui_asset_validation LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Test)

add_library(asset_validator STATIC asset_validator.cpp asset_validator.hpp)
target_include_directories(asset_validator PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(asset_validator PUBLIC Qt6::Core Qt6::Gui)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(asset_validator PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(gui_asset_qa main.cpp)
target_link_libraries(gui_asset_qa PRIVATE asset_validator)

add_executable(gui_asset_qa_tests tests.cpp)
target_link_libraries(gui_asset_qa_tests PRIVATE asset_validator Qt6::Test)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(gui_asset_qa_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
add_test(NAME gui_asset_qa_tests COMMAND gui_asset_qa_tests)

add_test(NAME cli_requires_registration
    COMMAND ${CMAKE_COMMAND}
        -DGUI_ASSET_QA_EXE=$<TARGET_FILE:gui_asset_qa>
        -DBUILD_DIR=${CMAKE_BINARY_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_requires_registration.cmake
)
