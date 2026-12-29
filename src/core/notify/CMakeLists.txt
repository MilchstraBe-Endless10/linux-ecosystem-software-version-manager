cmake_minimum_required(VERSION 3.16)
project(notification_digest LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core)

enable_testing()

add_library(notification_digest STATIC notification_digest.cpp)
target_compile_features(notification_digest PUBLIC cxx_std_17)
target_include_directories(notification_digest PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(notification_digest PUBLIC Qt6::Core)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(notification_digest PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(notification_digest_tests notification_digest_tests.cpp)
target_link_libraries(notification_digest_tests PRIVATE notification_digest)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(notification_digest_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME notification_digest_tests COMMAND notification_digest_tests)
