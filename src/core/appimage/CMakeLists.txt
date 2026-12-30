cmake_minimum_required(VERSION 3.16)
project(appimage_replace LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core)

enable_testing()
if (NOT TARGET desktop_update_source)
    add_subdirectory(../desktop desktop-core)
endif()

add_library(appimage_replace STATIC appimage_replace.cpp)
target_compile_features(appimage_replace PUBLIC cxx_std_17)
target_include_directories(appimage_replace PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(appimage_replace PUBLIC desktop_update_source Qt6::Core)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(appimage_replace PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(appimage_replace_tests appimage_replace_tests.cpp)
target_link_libraries(appimage_replace_tests PRIVATE appimage_replace)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(appimage_replace_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME appimage_replace_tests COMMAND appimage_replace_tests)
