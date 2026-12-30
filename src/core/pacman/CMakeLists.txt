cmake_minimum_required(VERSION 3.21)
project(pacman_inventory_adapter LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Network DBus Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(ALPM REQUIRED IMPORTED_TARGET libalpm)
find_program(DBUS_RUN_SESSION dbus-run-session REQUIRED)
if (NOT COSMOS_ISOLATED_TEST_ROOT)
    set(COSMOS_ISOLATED_TEST_ROOT "${CMAKE_CURRENT_BINARY_DIR}/isolated-qt-tests")
endif()
if (NOT COSMOS_TEST_RUNTIME_ROOT)
    string(SHA256 COSMOS_TEST_RUNTIME_KEY "${CMAKE_CURRENT_BINARY_DIR}")
    string(SUBSTRING "${COSMOS_TEST_RUNTIME_KEY}" 0 4 COSMOS_TEST_RUNTIME_KEY)
    if (DEFINED ENV{XDG_RUNTIME_DIR} AND IS_ABSOLUTE "$ENV{XDG_RUNTIME_DIR}")
        set(COSMOS_TEST_RUNTIME_BASE "$ENV{XDG_RUNTIME_DIR}")
    else()
        set(COSMOS_TEST_RUNTIME_BASE "/tmp")
    endif()
    set(COSMOS_TEST_RUNTIME_ROOT "${COSMOS_TEST_RUNTIME_BASE}/c${COSMOS_TEST_RUNTIME_KEY}")
endif()
if (NOT COSMOS_TEST_TMP_ROOT)
    if (DEFINED ENV{XDG_RUNTIME_DIR} AND IS_ABSOLUTE "$ENV{XDG_RUNTIME_DIR}")
        set(COSMOS_TEST_TMP_ROOT "$ENV{XDG_RUNTIME_DIR}/csm")
    else()
        set(COSMOS_TEST_TMP_ROOT "/tmp/csm")
    endif()
endif()
file(MAKE_DIRECTORY
    "${COSMOS_ISOLATED_TEST_ROOT}/broker/config"
    "${COSMOS_ISOLATED_TEST_ROOT}/broker/data"
    "${COSMOS_ISOLATED_TEST_ROOT}/broker/cache"
    "${COSMOS_ISOLATED_TEST_ROOT}/pacman/config"
    "${COSMOS_ISOLATED_TEST_ROOT}/pacman/data"
    "${COSMOS_ISOLATED_TEST_ROOT}/pacman/cache"
    "${COSMOS_TEST_RUNTIME_ROOT}"
    "${COSMOS_TEST_RUNTIME_ROOT}/p")
file(CHMOD "${COSMOS_TEST_RUNTIME_ROOT}" "${COSMOS_TEST_RUNTIME_ROOT}/p"
    "${COSMOS_TEST_TMP_ROOT}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
find_program(STAT_EXECUTABLE stat REQUIRED)
include(GNUInstallDirs)

option(COSMOS_INSTALL_SYSTEM_UPDATE_BROKER
    "Install the privileged system D-Bus Broker and its policies" OFF)
if (COSMOS_INSTALL_SYSTEM_UPDATE_BROKER)
    cmake_path(NORMAL_PATH CMAKE_INSTALL_PREFIX OUTPUT_VARIABLE COSMOS_BROKER_INSTALL_PREFIX)
    if (NOT COSMOS_BROKER_INSTALL_PREFIX STREQUAL "/usr")
        message(FATAL_ERROR
            "The system D-Bus/Polkit Broker must be packaged with CMAKE_INSTALL_PREFIX=/usr")
    endif()
endif()

if (NOT TARGET core_model)
    add_subdirectory(../model core-model)
endif()

add_library(pacman_inventory_adapter STATIC
    pacman_inventory_adapter.cpp
    pacman_candidate_adapter.cpp
    pacman_core_snapshot_adapter.cpp
    pacman_trusted_paths.cpp
    aur_helper_update.cpp
    pacman_update_plan.cpp
    pacman_update_execution.cpp
    pacman_update_verification.cpp
    pacman_update_history_store.cpp)
target_compile_features(pacman_inventory_adapter PUBLIC cxx_std_17)
target_include_directories(pacman_inventory_adapter PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../model
)
target_link_libraries(pacman_inventory_adapter PUBLIC core_model PkgConfig::ALPM
    Qt6::Core Qt6::Network)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pacman_inventory_adapter PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(pacman_process_fixture process_fixture.cpp)
target_compile_features(pacman_process_fixture PRIVATE cxx_std_17)

add_executable(pacman_password_prompt_fixture process_fixture.cpp)
target_compile_features(pacman_password_prompt_fixture PRIVATE cxx_std_17)
target_compile_definitions(pacman_password_prompt_fixture PRIVATE
    COSMOS_PASSWORD_PROMPT_FIXTURE=1
)

add_library(pacman_update_worker_support STATIC pacman_update_worker.cpp)
target_compile_features(pacman_update_worker_support PUBLIC cxx_std_17)
target_include_directories(pacman_update_worker_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pacman_update_worker_support PUBLIC
    pacman_inventory_adapter Qt6::Core Qt6::Network Qt6::DBus)

add_library(pacman_update_worker_fixture_support STATIC pacman_update_worker.cpp)
target_compile_features(pacman_update_worker_fixture_support PUBLIC cxx_std_17)
target_include_directories(pacman_update_worker_fixture_support PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(pacman_update_worker_fixture_support PRIVATE
    COSMOS_PACMAN_WORKER_TEST_MODE=1
    COSMOS_PACMAN_WORKER_TEST_FIXTURE_PATH="$<TARGET_FILE:pacman_process_fixture>"
)
target_link_libraries(pacman_update_worker_fixture_support PUBLIC
    pacman_inventory_adapter Qt6::Core Qt6::Network Qt6::DBus)
add_dependencies(pacman_update_worker_fixture_support pacman_process_fixture)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pacman_update_worker_support PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(pacman_update_worker_fixture_support PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(pacman_update_worker pacman_update_worker_main.cpp)
target_compile_features(pacman_update_worker PRIVATE cxx_std_17)
target_link_libraries(pacman_update_worker PRIVATE pacman_update_worker_support)

# This separate executable compiles the same IPC/worker implementation with a
# fixed temporary child and test-only task capability; it is never installed.
add_executable(pacman_update_worker_fixture pacman_update_worker_main.cpp)
target_compile_features(pacman_update_worker_fixture PRIVATE cxx_std_17)
target_link_libraries(pacman_update_worker_fixture PRIVATE
    pacman_update_worker_fixture_support)
add_dependencies(pacman_update_worker_fixture pacman_process_fixture)

# Test-only worker variant: it uses the same production Broker IPC path but
# targets the private session bus created by the isolated Qt integration test.
add_library(pacman_update_worker_session_test_support STATIC pacman_update_worker.cpp)
set_target_properties(pacman_update_worker_session_test_support PROPERTIES AUTOMOC ON)
target_compile_features(pacman_update_worker_session_test_support PUBLIC cxx_std_17)
target_include_directories(pacman_update_worker_session_test_support PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(pacman_update_worker_session_test_support PRIVATE
    COSMOS_PACMAN_WORKER_SESSION_BUS_TEST=1)
target_link_libraries(pacman_update_worker_session_test_support PUBLIC
    pacman_inventory_adapter Qt6::Core Qt6::Network Qt6::DBus)
add_executable(pacman_update_worker_session_test_fixture pacman_update_worker_main.cpp)
target_compile_features(pacman_update_worker_session_test_fixture PRIVATE cxx_std_17)
target_link_libraries(pacman_update_worker_session_test_fixture PRIVATE
    pacman_update_worker_session_test_support)

add_library(pacman_update_broker_support STATIC
    system_update_broker.cpp
    system_update_broker_preflight.cpp)
set_target_properties(pacman_update_broker_support PROPERTIES AUTOMOC ON)
target_compile_features(pacman_update_broker_support PUBLIC cxx_std_17)
target_include_directories(pacman_update_broker_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pacman_update_broker_support PUBLIC
    pacman_inventory_adapter Qt6::Core Qt6::DBus)

add_executable(pacman_update_broker system_update_broker_main.cpp)
target_compile_features(pacman_update_broker PRIVATE cxx_std_17)
target_link_libraries(pacman_update_broker PRIVATE pacman_update_broker_support)

# The fixture service is a separate, uninstalled process. Its permissive
# authorization and temporary child are not compiled into the production broker.
add_executable(pacman_update_broker_fixture system_update_broker_fixture_main.cpp)
target_compile_features(pacman_update_broker_fixture PRIVATE cxx_std_17)
target_compile_definitions(pacman_update_broker_fixture PRIVATE
    PACMAN_PROCESS_FIXTURE_PATH="$<TARGET_FILE:pacman_process_fixture>"
)
target_link_libraries(pacman_update_broker_fixture PRIVATE pacman_update_broker_support)
add_dependencies(pacman_update_broker_fixture pacman_process_fixture)

configure_file(data/org.cosmos.SoftwareVersionManager1.service.in
    ${CMAKE_CURRENT_BINARY_DIR}/org.cosmos.SoftwareVersionManager1.service @ONLY)
if (COSMOS_INSTALL_SYSTEM_UPDATE_BROKER)
    # The service file embeds the configured absolute libexec path. Reject
    # cmake --install --prefix overrides that would separate it from the binary
    # or move D-Bus/Polkit files outside their system search directories.
    install(CODE "if(NOT CMAKE_INSTALL_PREFIX STREQUAL \"/usr\")
        message(FATAL_ERROR \"System Broker install prefix must remain /usr\")
    endif()")
    install(TARGETS pacman_update_broker
        RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/cosmos-software-version-manager
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
                    GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    install(DIRECTORY DESTINATION
        ${CMAKE_INSTALL_LIBEXECDIR}/cosmos-software-version-manager
        DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
                              GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.cosmos.SoftwareVersionManager1.service
        DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/system-services
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    install(DIRECTORY DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/system-services
        DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
                              GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    install(FILES data/org.cosmos.SoftwareVersionManager1.conf
        DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/system.d
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    install(DIRECTORY DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/system.d
        DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
                              GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    install(FILES data/org.cosmos.SoftwareVersionManager.policy
        DESTINATION ${CMAKE_INSTALL_DATADIR}/polkit-1/actions
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    install(DIRECTORY DESTINATION ${CMAKE_INSTALL_DATADIR}/polkit-1/actions
        DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
                              GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
else()
    message(STATUS
        "System update Broker deployment files are excluded; enable COSMOS_INSTALL_SYSTEM_UPDATE_BROKER with prefix /usr to package them")
endif()

add_executable(pacman_inventory_adapter_tests tests.cpp)
target_link_libraries(pacman_inventory_adapter_tests PRIVATE
    pacman_inventory_adapter pacman_update_worker_support)
target_link_libraries(pacman_inventory_adapter_tests PRIVATE Qt6::Core)
target_compile_definitions(pacman_inventory_adapter_tests PRIVATE
    PACMAN_PROCESS_FIXTURE="$<TARGET_FILE:pacman_process_fixture>"
    PACMAN_PASSWORD_FIXTURE="$<TARGET_FILE:pacman_password_prompt_fixture>"
    PACMAN_WORKER_PRODUCTION="$<TARGET_FILE:pacman_update_worker>"
    PACMAN_WORKER_FIXTURE="$<TARGET_FILE:pacman_update_worker_fixture>"
)
add_dependencies(pacman_inventory_adapter_tests
    pacman_process_fixture pacman_password_prompt_fixture pacman_update_worker
    pacman_update_worker_fixture)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pacman_inventory_adapter_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(pacman_update_broker_tests ../../../tests/system_update_broker_tests.cpp)
target_link_libraries(pacman_update_broker_tests PRIVATE
    Qt6::Core Qt6::DBus Qt6::Test)
target_compile_definitions(pacman_update_broker_tests PRIVATE
    PACMAN_BROKER_FIXTURE="$<TARGET_FILE:pacman_update_broker_fixture>"
    PACMAN_BROKER_CLIENT_FIXTURE="$<TARGET_FILE:pacman_update_broker_client_fixture>"
)
add_executable(pacman_update_broker_client_fixture
    ../../../tests/system_update_broker_client_fixture.cpp)
target_link_libraries(pacman_update_broker_client_fixture PRIVATE Qt6::Core Qt6::DBus)
add_dependencies(pacman_update_broker_tests pacman_update_broker_fixture
    pacman_update_broker_client_fixture)
enable_testing()

add_test(NAME pacman_inventory_adapter_tests
    COMMAND ${CMAKE_COMMAND} -E env
        --unset=DISPLAY --unset=WAYLAND_DISPLAY --unset=WAYLAND_SOCKET
        --unset=XDG_SESSION_TYPE --unset=XDG_SESSION_DESKTOP --unset=DESKTOP_SESSION
        --unset=DBUS_SESSION_BUS_ADDRESS --unset=DBUS_STARTER_ADDRESS
        --unset=DBUS_STARTER_BUS_TYPE
        XDG_RUNTIME_DIR=${COSMOS_TEST_RUNTIME_ROOT}/p
        TMPDIR=${COSMOS_TEST_TMP_ROOT}
        XDG_CONFIG_HOME=${COSMOS_ISOLATED_TEST_ROOT}/pacman/config
        XDG_DATA_HOME=${COSMOS_ISOLATED_TEST_ROOT}/pacman/data
        XDG_CACHE_HOME=${COSMOS_ISOLATED_TEST_ROOT}/pacman/cache
        DBUS_SYSTEM_BUS_ADDRESS=unix:path=${COSMOS_ISOLATED_TEST_ROOT}/pacman/no-system-bus.sock
        TZ=UTC QT_QPA_PLATFORM=offscreen QT_QPA_PLATFORMTHEME=generic
        XDG_CURRENT_DESKTOP=generic
        ${DBUS_RUN_SESSION} -- $<TARGET_FILE:pacman_inventory_adapter_tests>)
add_test(NAME pacman_update_broker_tests
    COMMAND ${CMAKE_COMMAND} -E env
        --unset=DISPLAY --unset=WAYLAND_DISPLAY --unset=WAYLAND_SOCKET
        --unset=XDG_SESSION_TYPE --unset=XDG_SESSION_DESKTOP --unset=DESKTOP_SESSION
        --unset=DBUS_SESSION_BUS_ADDRESS --unset=DBUS_STARTER_ADDRESS
        --unset=DBUS_STARTER_BUS_TYPE
        XDG_RUNTIME_DIR=${COSMOS_TEST_RUNTIME_ROOT}/p
        TMPDIR=${COSMOS_TEST_TMP_ROOT}
        DBUS_SYSTEM_BUS_ADDRESS=unix:path=${COSMOS_ISOLATED_TEST_ROOT}/broker/no-system-bus.sock
        XDG_CONFIG_HOME=${COSMOS_ISOLATED_TEST_ROOT}/broker/config
        XDG_DATA_HOME=${COSMOS_ISOLATED_TEST_ROOT}/broker/data
        XDG_CACHE_HOME=${COSMOS_ISOLATED_TEST_ROOT}/broker/cache
        TZ=UTC QT_QPA_PLATFORM=offscreen QT_QPA_PLATFORMTHEME=generic
        XDG_CURRENT_DESKTOP=generic
        ${DBUS_RUN_SESSION} -- $<TARGET_FILE:pacman_update_broker_tests>)
set_tests_properties(pacman_update_broker_tests PROPERTIES TIMEOUT 45)

add_executable(pacman_update_broker_preflight_tests
    ../../../tests/system_update_broker_preflight_tests.cpp)
target_link_libraries(pacman_update_broker_preflight_tests PRIVATE
    pacman_update_broker_support Qt6::Core Qt6::Test)
add_test(NAME pacman_update_broker_preflight_tests
    COMMAND $<TARGET_FILE:pacman_update_broker_preflight_tests>)

add_executable(pacman_update_verification_tests
    tests/pacman_update_verification_tests.cpp)
target_link_libraries(pacman_update_verification_tests PRIVATE
    pacman_inventory_adapter Qt6::Test)
add_test(NAME pacman_update_verification_tests
    COMMAND $<TARGET_FILE:pacman_update_verification_tests>)

add_executable(pacman_update_history_store_tests
    tests/pacman_update_history_store_tests.cpp)
target_link_libraries(pacman_update_history_store_tests PRIVATE
    pacman_inventory_adapter Qt6::Test)
add_test(NAME pacman_update_history_store_tests
    COMMAND $<TARGET_FILE:pacman_update_history_store_tests>)

add_executable(pacman_aur_helper_update_tests aur_helper_update_tests.cpp)
target_link_libraries(pacman_aur_helper_update_tests PRIVATE
    pacman_inventory_adapter)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pacman_aur_helper_update_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME pacman_aur_helper_update_tests
    COMMAND $<TARGET_FILE:pacman_aur_helper_update_tests>)

add_test(NAME system_broker_install_contract
    COMMAND ${CMAKE_COMMAND}
        -DBROKER_BUILD_DIR=${CMAKE_BINARY_DIR}
        -DBUILD_CONFIG=$<CONFIG>
        -DSOURCE_ROOT=${CMAKE_CURRENT_SOURCE_DIR}/../../..
        -DSTAGE_BASE=${COSMOS_TEST_TMP_ROOT}
        -DSTAT_EXECUTABLE=${STAT_EXECUTABLE}
        -DINSTALL_PREFIX=${CMAKE_INSTALL_PREFIX}
        -DINSTALL_LIBEXECDIR=${CMAKE_INSTALL_LIBEXECDIR}
        -DEXPECT_BROKER_INSTALL=$<BOOL:${COSMOS_INSTALL_SYSTEM_UPDATE_BROKER}>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/../../../tests/system_broker_install_contract.cmake)
