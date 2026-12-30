cmake_minimum_required(VERSION 3.16)
project(task_queue LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core)

enable_testing()

add_library(task_queue STATIC task_queue.cpp)
target_compile_features(task_queue PUBLIC cxx_std_17)
target_include_directories(task_queue PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(task_queue PUBLIC Qt6::Core)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(task_queue PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(task_queue_tests task_queue_tests.cpp)
target_link_libraries(task_queue_tests PRIVATE task_queue)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(task_queue_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME task_queue_tests COMMAND task_queue_tests)
