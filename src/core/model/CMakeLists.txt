cmake_minimum_required(VERSION 3.21)
project(cosmos_core_model LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core)
set(CMAKE_AUTOMOC ON)
include(CTest)

add_library(version_id STATIC version_id.cpp)
target_compile_features(version_id PUBLIC cxx_std_17)
target_include_directories(version_id PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(core_model STATIC
    core_model.cpp
    manager_version_probe.cpp
    project_dependency_audit.cpp
    update_check_policy.cpp
    notification_event.cpp
    notification_history_store.cpp
    notification_history_store.hpp
)
target_compile_features(core_model PUBLIC cxx_std_17)
target_include_directories(core_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(core_model PUBLIC version_id Qt6::Core)

add_library(qt_software_list_model STATIC
    qt_software_list_model.cpp
    qt_software_list_model.hpp
)
target_compile_features(qt_software_list_model PUBLIC cxx_std_17)
target_include_directories(qt_software_list_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(qt_software_list_model PUBLIC core_model Qt6::Core)

if (BUILD_TESTING)
    add_executable(version_id_tests version_id_tests.cpp)
    target_link_libraries(version_id_tests PRIVATE version_id)
    add_test(NAME version_id_tests COMMAND version_id_tests)

    add_executable(core_model_tests core_model_tests.cpp)
    target_link_libraries(core_model_tests PRIVATE core_model)
    add_test(NAME core_model_tests COMMAND core_model_tests)

    add_executable(manager_version_probe_tests manager_version_probe_tests.cpp)
    target_link_libraries(manager_version_probe_tests PRIVATE core_model Qt6::Core)
    add_test(NAME manager_version_probe_tests COMMAND manager_version_probe_tests)

    add_executable(update_check_policy_tests update_check_policy_tests.cpp)
    target_link_libraries(update_check_policy_tests PRIVATE core_model)
    add_test(NAME update_check_policy_tests COMMAND update_check_policy_tests)

    add_executable(project_dependency_audit_tests project_dependency_audit_tests.cpp)
    target_link_libraries(project_dependency_audit_tests PRIVATE core_model Qt6::Core)
    add_test(NAME project_dependency_audit_tests COMMAND project_dependency_audit_tests)

    add_executable(notification_history_tests notification_history_tests.cpp)
    target_link_libraries(notification_history_tests PRIVATE core_model Qt6::Core)
    add_test(NAME notification_history_tests COMMAND notification_history_tests)

    add_executable(qt_model_tests qt_model_tests.cpp)
    target_link_libraries(qt_model_tests PRIVATE qt_software_list_model)
    add_test(NAME qt_model_tests COMMAND qt_model_tests)
endif()
