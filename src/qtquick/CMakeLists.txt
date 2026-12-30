cmake_minimum_required(VERSION 3.21)
project(cosmos_software_version_manager VERSION 0.1.0 LANGUAGES CXX)
include(GNUInstallDirs)
add_compile_definitions(COSMOS_APP_VERSION="${PROJECT_VERSION}")

find_package(Qt6 6.8 REQUIRED COMPONENTS Core DBus Gui Qml Quick QuickControls2 QuickTest ShaderTools Test)
find_program(DBUS_RUN_SESSION dbus-run-session REQUIRED)
qt_standard_project_setup(REQUIRES 6.8)
enable_testing()

if (NOT COSMOS_ISOLATED_TEST_ROOT)
    set(COSMOS_ISOLATED_TEST_ROOT "${CMAKE_CURRENT_BINARY_DIR}/isolated-qt-tests")
endif()
set(COSMOS_GUI_QML_INSTALL_DIR "${CMAKE_INSTALL_DATADIR}/cosmos-software-version-manager/qml")
string(SHA256 COSMOS_TEST_RUNTIME_KEY "${CMAKE_CURRENT_BINARY_DIR}")
string(SUBSTRING "${COSMOS_TEST_RUNTIME_KEY}" 0 4 COSMOS_TEST_RUNTIME_KEY)
if (DEFINED ENV{XDG_RUNTIME_DIR} AND IS_ABSOLUTE "$ENV{XDG_RUNTIME_DIR}")
    set(COSMOS_TEST_RUNTIME_BASE "$ENV{XDG_RUNTIME_DIR}")
else()
    set(COSMOS_TEST_RUNTIME_BASE "/tmp")
endif()
set(COSMOS_TEST_RUNTIME_ROOT "${COSMOS_TEST_RUNTIME_BASE}/c${COSMOS_TEST_RUNTIME_KEY}")
if (NOT COSMOS_TEST_TMP_ROOT)
    set(COSMOS_TEST_TMP_ROOT "${COSMOS_TEST_RUNTIME_BASE}/csm")
endif()
file(MAKE_DIRECTORY
    "${COSMOS_ISOLATED_TEST_ROOT}/software-model/config"
    "${COSMOS_ISOLATED_TEST_ROOT}/software-model/data"
    "${COSMOS_ISOLATED_TEST_ROOT}/software-model/cache"
    "${COSMOS_ISOLATED_TEST_ROOT}/quick/config"
    "${COSMOS_ISOLATED_TEST_ROOT}/quick/data"
    "${COSMOS_ISOLATED_TEST_ROOT}/quick/cache"
    "${COSMOS_ISOLATED_TEST_ROOT}/metrics/config"
    "${COSMOS_ISOLATED_TEST_ROOT}/metrics/data"
    "${COSMOS_ISOLATED_TEST_ROOT}/metrics/cache"
    "${COSMOS_ISOLATED_TEST_ROOT}/capture/config"
    "${COSMOS_ISOLATED_TEST_ROOT}/capture/data"
    "${COSMOS_ISOLATED_TEST_ROOT}/capture/cache"
    "${COSMOS_ISOLATED_TEST_ROOT}/capture/state"
    "${COSMOS_ISOLATED_TEST_ROOT}/inventory/config"
    "${COSMOS_ISOLATED_TEST_ROOT}/inventory/data"
    "${COSMOS_ISOLATED_TEST_ROOT}/inventory/cache"
    "${COSMOS_ISOLATED_TEST_ROOT}/layout/config"
    "${COSMOS_ISOLATED_TEST_ROOT}/layout/data"
    "${COSMOS_ISOLATED_TEST_ROOT}/layout/cache"
    "${COSMOS_ISOLATED_TEST_ROOT}/broker/config"
    "${COSMOS_ISOLATED_TEST_ROOT}/broker/data"
    "${COSMOS_ISOLATED_TEST_ROOT}/broker/cache"
    "${COSMOS_TEST_RUNTIME_ROOT}"
    "${COSMOS_TEST_TMP_ROOT}")
file(CHMOD "${COSMOS_TEST_RUNTIME_ROOT}" "${COSMOS_TEST_TMP_ROOT}"
    PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)

add_subdirectory(../core/flatpak flatpak-core)
add_subdirectory(../core/npm-global npm-global-core)
add_subdirectory(../core/pnpm-global pnpm-global-core)
add_subdirectory(../core/bun-global bun-global-core)
add_subdirectory(../core/pacman pacman-core)
add_subdirectory(../core/pipx pipx-core)
add_subdirectory(../core/mise mise-core)
add_subdirectory(../core/uv uv-core)
add_subdirectory(../core/rpm rpm-core)
add_subdirectory(../core/apt dpkg-core)
add_subdirectory(../core/desktop desktop-core)
add_subdirectory(../core/task_queue task-queue-core)
add_subdirectory(../core/recovery recovery-core)
add_subdirectory(../core/notify notify-core)
add_subdirectory(../core/autoupdate autoupdate-core)
add_subdirectory(../core/appimage appimage-core)

qt_add_executable(cosmos_software_version_manager main.cpp)
target_compile_features(cosmos_software_version_manager PRIVATE cxx_std_17)
option(COSMOS_FAST_DEV_BUILD "Compile the large GUI translation unit with -O1 for faster iteration" OFF)
if(COSMOS_FAST_DEV_BUILD)
    target_compile_options(cosmos_software_version_manager PRIVATE -O1)
endif()
target_compile_definitions(cosmos_software_version_manager PRIVATE
    GUI_APP_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    GUI_APP_INSTALL_QML_RELATIVE_DIR="../${COSMOS_GUI_QML_INSTALL_DIR}"
    COSMOS_WORKSPACE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/../.."
    PACMAN_UPDATE_WORKER_PATH="$<TARGET_FILE:pacman_update_worker>"
)
target_link_libraries(cosmos_software_version_manager PRIVATE
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    qt_software_list_model
    flatpak_cli_adapter
    npm_global_adapter
    pnpm_global_adapter
    bun_global_adapter
    pipx_adapter
    pacman_inventory_adapter
    pacman_update_worker_support
    mise_adapter
    uv_adapter
    rpm_inventory_adapter
    dpkg_inventory_adapter
    desktop_update_source
    task_queue
    recovery_diagnostics
    notification_digest
    auto_update_whitelist
    appimage_replace
)
add_dependencies(cosmos_software_version_manager pacman_update_worker)

qt_add_executable(cosmos_native_wayland_acceptance main.cpp)
target_compile_features(cosmos_native_wayland_acceptance PRIVATE cxx_std_17)
target_compile_definitions(cosmos_native_wayland_acceptance PRIVATE
    GUI_APP_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    GUI_APP_INSTALL_QML_RELATIVE_DIR="../${COSMOS_GUI_QML_INSTALL_DIR}"
    COSMOS_WORKSPACE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/../.."
    COSMOS_NATIVE_ACCEPTANCE=1
    PACMAN_UPDATE_WORKER_PATH="$<TARGET_FILE:pacman_update_worker>"
)
target_link_libraries(cosmos_native_wayland_acceptance PRIVATE
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Test
    qt_software_list_model
    flatpak_cli_adapter
    npm_global_adapter
    pnpm_global_adapter
    bun_global_adapter
    pipx_adapter
    pacman_inventory_adapter
    pacman_update_worker_support
    mise_adapter
    uv_adapter
    rpm_inventory_adapter
    dpkg_inventory_adapter
    desktop_update_source
    task_queue
    recovery_diagnostics
    notification_digest
    auto_update_whitelist
    appimage_replace
)
add_dependencies(cosmos_native_wayland_acceptance pacman_update_worker)

# This target compiles the real SoftwareModel and Main.qml with only the worker
# transport redirected to the private session-bus test fixture. It never uses
# the QML test adapter or the production system bus/Polkit path.
qt_add_executable(software_model_broker_e2e
    main.cpp
    ../../tests/software_model_broker_e2e.cpp)
target_compile_features(software_model_broker_e2e PRIVATE cxx_std_17)
target_compile_definitions(software_model_broker_e2e PRIVATE
    GUI_APP_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    GUI_APP_INSTALL_QML_RELATIVE_DIR="../${COSMOS_GUI_QML_INSTALL_DIR}"
    COSMOS_WORKSPACE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/../.."
    COSMOS_SOFTWAREMODEL_BROKER_E2E=1
    PACMAN_UPDATE_WORKER_PATH="$<TARGET_FILE:pacman_update_worker_session_test_fixture>"
    PACMAN_BROKER_FIXTURE_PATH="$<TARGET_FILE:pacman_update_broker_fixture>"
    PACMAN_PROCESS_FIXTURE_PATH="$<TARGET_FILE:pacman_process_fixture>"
)
target_link_libraries(software_model_broker_e2e PRIVATE
    Qt6::Core Qt6::DBus Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Test
    qt_software_list_model
    flatpak_cli_adapter npm_global_adapter pnpm_global_adapter bun_global_adapter
    pipx_adapter pacman_inventory_adapter pacman_update_worker_session_test_support
    mise_adapter uv_adapter rpm_inventory_adapter dpkg_inventory_adapter desktop_update_source task_queue recovery_diagnostics notification_digest auto_update_whitelist appimage_replace)
add_dependencies(software_model_broker_e2e pacman_update_worker_session_test_fixture
    pacman_update_broker_fixture pacman_process_fixture)
add_test(NAME software_model_broker_e2e
    COMMAND ${CMAKE_COMMAND} -E env
        --unset=DISPLAY --unset=WAYLAND_DISPLAY --unset=WAYLAND_SOCKET
        --unset=XDG_SESSION_TYPE --unset=XDG_SESSION_DESKTOP --unset=DESKTOP_SESSION
        --unset=DBUS_SESSION_BUS_ADDRESS --unset=DBUS_STARTER_ADDRESS
        --unset=DBUS_STARTER_BUS_TYPE
        XDG_RUNTIME_DIR=${COSMOS_TEST_RUNTIME_ROOT}
        TMPDIR=${COSMOS_TEST_TMP_ROOT}
        DBUS_SYSTEM_BUS_ADDRESS=unix:path=${COSMOS_ISOLATED_TEST_ROOT}/software-model/no-system-bus.sock
        XDG_CONFIG_HOME=${COSMOS_ISOLATED_TEST_ROOT}/software-model/config
        XDG_DATA_HOME=${COSMOS_ISOLATED_TEST_ROOT}/software-model/data
        XDG_CACHE_HOME=${COSMOS_ISOLATED_TEST_ROOT}/software-model/cache
        TZ=UTC
        QT_FORCE_STDERR_LOGGING=1
        QT_QPA_PLATFORM=offscreen QT_QPA_PLATFORMTHEME=generic XDG_CURRENT_DESKTOP=generic
        ${DBUS_RUN_SESSION} -- $<TARGET_FILE:software_model_broker_e2e> --software-model-broker-e2e)
# This integration test drives the full formal SoftwareModel and Main.qml
# through repeated scans, D-Bus delivery, and several independent workflows.
# Its observed runtime is close to 45 seconds on the target host, so leave
# headroom for slower isolated runs instead of timing out a progressing test.
set_tests_properties(software_model_broker_e2e PROPERTIES TIMEOUT 120)

qt_add_executable(flatpak_cli_real_integration_tests ../../tests/flatpak_cli_real_integration.cpp)
target_link_libraries(flatpak_cli_real_integration_tests PRIVATE
    Qt6::Core
    flatpak_cli_adapter
    qt_software_list_model
)

add_test(NAME qtquick_inventory_contract
    COMMAND ${CMAKE_COMMAND} -E env
        --unset=DISPLAY --unset=WAYLAND_DISPLAY --unset=WAYLAND_SOCKET
        --unset=XDG_SESSION_TYPE --unset=XDG_SESSION_DESKTOP --unset=DESKTOP_SESSION
        --unset=DBUS_SESSION_BUS_ADDRESS --unset=DBUS_STARTER_ADDRESS
        --unset=DBUS_STARTER_BUS_TYPE
        XDG_RUNTIME_DIR=${COSMOS_TEST_RUNTIME_ROOT}
        TMPDIR=${COSMOS_TEST_TMP_ROOT}
        DBUS_SYSTEM_BUS_ADDRESS=unix:path=${COSMOS_ISOLATED_TEST_ROOT}/inventory/no-system-bus.sock
        XDG_CONFIG_HOME=${COSMOS_ISOLATED_TEST_ROOT}/inventory/config
        XDG_DATA_HOME=${COSMOS_ISOLATED_TEST_ROOT}/inventory/data
        XDG_CACHE_HOME=${COSMOS_ISOLATED_TEST_ROOT}/inventory/cache
        TZ=UTC QT_QPA_PLATFORM=offscreen QT_QPA_PLATFORMTHEME=generic
        XDG_CURRENT_DESKTOP=generic
        ${DBUS_RUN_SESSION} -- $<TARGET_FILE:cosmos_software_version_manager> --self-test)

add_test(NAME qtquick_exit_after_metrics_without_output
    COMMAND ${CMAKE_COMMAND} -E env
        --unset=DISPLAY --unset=WAYLAND_DISPLAY --unset=WAYLAND_SOCKET
        --unset=XDG_SESSION_TYPE --unset=XDG_SESSION_DESKTOP --unset=DESKTOP_SESSION
        --unset=DBUS_SESSION_BUS_ADDRESS --unset=DBUS_STARTER_ADDRESS
        --unset=DBUS_STARTER_BUS_TYPE
        XDG_RUNTIME_DIR=${COSMOS_TEST_RUNTIME_ROOT}
        TMPDIR=${COSMOS_TEST_TMP_ROOT}
        DBUS_SYSTEM_BUS_ADDRESS=unix:path=${COSMOS_ISOLATED_TEST_ROOT}/metrics/no-system-bus.sock
        XDG_CONFIG_HOME=${COSMOS_ISOLATED_TEST_ROOT}/metrics/config
        XDG_DATA_HOME=${COSMOS_ISOLATED_TEST_ROOT}/metrics/data
        XDG_CACHE_HOME=${COSMOS_ISOLATED_TEST_ROOT}/metrics/cache
        TZ=UTC
        QT_FORCE_STDERR_LOGGING=1
        QT_QPA_PLATFORM=offscreen QT_QPA_PLATFORMTHEME=generic XDG_CURRENT_DESKTOP=generic
        ${DBUS_RUN_SESSION} -- $<TARGET_FILE:cosmos_software_version_manager>
        --stress-test --records 1 --duration 3 --exit-after-metrics)
set_tests_properties(qtquick_exit_after_metrics_without_output PROPERTIES
    # Includes cold QML/asset startup before the requested 3-second sample.
    # This is a runaway guard, not a product startup performance threshold.
    TIMEOUT 30
)

# Requested verification outputs must affect the production process exit code.
add_test(NAME qtquick_capture_output_contract
    COMMAND ${CMAKE_COMMAND} -E env
        --unset=DISPLAY --unset=WAYLAND_DISPLAY --unset=WAYLAND_SOCKET
        --unset=XDG_CURRENT_DESKTOP --unset=XDG_SESSION_TYPE
        --unset=XDG_SESSION_DESKTOP --unset=DESKTOP_SESSION
        --unset=HYPRLAND_INSTANCE_SIGNATURE --unset=SWAYSOCK
        --unset=DBUS_SESSION_BUS_ADDRESS --unset=DBUS_STARTER_ADDRESS
        --unset=DBUS_STARTER_BUS_TYPE
        XDG_RUNTIME_DIR=${COSMOS_TEST_RUNTIME_ROOT}
        TMPDIR=${COSMOS_TEST_TMP_ROOT}
        DBUS_SYSTEM_BUS_ADDRESS=unix:path=${COSMOS_ISOLATED_TEST_ROOT}/capture/no-system-bus.sock
        XDG_CONFIG_HOME=${COSMOS_ISOLATED_TEST_ROOT}/capture/config
        XDG_DATA_HOME=${COSMOS_ISOLATED_TEST_ROOT}/capture/data
        XDG_CACHE_HOME=${COSMOS_ISOLATED_TEST_ROOT}/capture/cache
        XDG_STATE_HOME=${COSMOS_ISOLATED_TEST_ROOT}/capture/state
        QT_FORCE_STDERR_LOGGING=1 QT_QPA_PLATFORM=offscreen
        QT_QPA_PLATFORMTHEME=generic QT_QUICK_BACKEND=software
        QT_QUICK_DIALOGS_NO_NATIVE=1 GTK_USE_PORTAL=0 GSETTINGS_BACKEND=memory
        ${DBUS_RUN_SESSION} -- ${CMAKE_COMMAND}
        -DAPP=$<TARGET_FILE:cosmos_software_version_manager>
        -DTEST_ROOT=${COSMOS_ISOLATED_TEST_ROOT}/capture
        -P ${CMAKE_CURRENT_SOURCE_DIR}/../../tests/runtime_capture_contract.cmake)
# Process limits are runaway protection, not a UI performance requirement.
set_tests_properties(qtquick_capture_output_contract PROPERTIES TIMEOUT 130)

qt_add_executable(workbench_interaction_tests ../../tests/qtquick_test_main.cpp)
target_link_libraries(workbench_interaction_tests PRIVATE Qt6::QuickTest Qt6::Quick Qt6::Qml Qt6::Gui Qt6::Test pacman_inventory_adapter pacman_update_worker_session_test_support)
target_compile_definitions(workbench_interaction_tests PRIVATE
    COSMOS_WORKSPACE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/../.."
    PACMAN_PROCESS_FIXTURE="$<TARGET_FILE:pacman_process_fixture>"
    PACMAN_WORKER_PRODUCTION="$<TARGET_FILE:pacman_update_worker>"
    PACMAN_WORKER_FIXTURE="$<TARGET_FILE:pacman_update_worker_fixture>"
    PACMAN_WORKER_BROKER_TEST="$<TARGET_FILE:pacman_update_worker_session_test_fixture>"
    PACMAN_BROKER_FIXTURE="$<TARGET_FILE:pacman_update_broker_fixture>"
)
add_dependencies(workbench_interaction_tests pacman_process_fixture pacman_update_worker
    pacman_update_worker_fixture pacman_update_worker_session_test_fixture
    pacman_update_broker_fixture)
add_test(NAME workbench_interaction_tests
    COMMAND ${CMAKE_COMMAND} -E env
        --unset=DISPLAY --unset=WAYLAND_DISPLAY --unset=WAYLAND_SOCKET
        --unset=XDG_SESSION_TYPE --unset=XDG_SESSION_DESKTOP --unset=DESKTOP_SESSION
        --unset=DBUS_SESSION_BUS_ADDRESS --unset=DBUS_STARTER_ADDRESS
        --unset=DBUS_STARTER_BUS_TYPE
        XDG_RUNTIME_DIR=${COSMOS_TEST_RUNTIME_ROOT}
        TMPDIR=${COSMOS_TEST_TMP_ROOT}
        DBUS_SYSTEM_BUS_ADDRESS=unix:path=${COSMOS_ISOLATED_TEST_ROOT}/quick/no-system-bus.sock
        XDG_CONFIG_HOME=${COSMOS_ISOLATED_TEST_ROOT}/quick/config
        XDG_DATA_HOME=${COSMOS_ISOLATED_TEST_ROOT}/quick/data
        XDG_CACHE_HOME=${COSMOS_ISOLATED_TEST_ROOT}/quick/cache
        TZ=UTC
        QT_QPA_PLATFORM=offscreen QT_QPA_PLATFORMTHEME=generic XDG_CURRENT_DESKTOP=generic
        QUICK_TEST_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/../../tests/qml
        ${DBUS_RUN_SESSION} -- $<TARGET_FILE:workbench_interaction_tests>)
# The full formal QML suite now includes lifecycle, multi-size layout and
# pixel regressions (146 cases: measured 187.4 s in iteration-630). Keep a
# bounded suite budget; individual condition waits and assertions are unchanged.
set_tests_properties(workbench_interaction_tests PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/qml"
    TIMEOUT 300
)

find_package(Python3 QUIET COMPONENTS Interpreter)
find_program(COSMOS_XVFB_RUN xvfb-run)
if (Python3_Interpreter_FOUND AND COSMOS_XVFB_RUN)
    add_test(NAME workbench_backdrop_rhi
        COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/run_workbench_backdrop_rhi.py"
            --binary $<TARGET_FILE:workbench_interaction_tests>
            --qml "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/qml_gl"
            --xvfb "${COSMOS_XVFB_RUN}" --dbus "${DBUS_RUN_SESSION}")
    set_tests_properties(workbench_backdrop_rhi PROPERTIES TIMEOUT 75)
endif()

qt_add_executable(system_theme_icon_provider_tests ../../tests/system_theme_icon_provider_tests.cpp)
target_link_libraries(system_theme_icon_provider_tests PRIVATE Qt6::Quick Qt6::Gui Qt6::Test)
add_test(NAME system_theme_icon_provider_tests
    COMMAND ${CMAKE_COMMAND} -E env
        --unset=DISPLAY --unset=WAYLAND_DISPLAY --unset=WAYLAND_SOCKET
        --unset=XDG_SESSION_TYPE --unset=XDG_SESSION_DESKTOP --unset=DESKTOP_SESSION
        --unset=DBUS_SESSION_BUS_ADDRESS --unset=DBUS_STARTER_ADDRESS
        --unset=DBUS_STARTER_BUS_TYPE
        XDG_RUNTIME_DIR=${COSMOS_TEST_RUNTIME_ROOT}
        TMPDIR=${COSMOS_TEST_TMP_ROOT}
        DBUS_SYSTEM_BUS_ADDRESS=unix:path=${COSMOS_ISOLATED_TEST_ROOT}/quick/no-system-bus.sock
        XDG_CONFIG_HOME=${COSMOS_ISOLATED_TEST_ROOT}/quick/config
        XDG_DATA_HOME=${COSMOS_ISOLATED_TEST_ROOT}/quick/data
        XDG_CACHE_HOME=${COSMOS_ISOLATED_TEST_ROOT}/quick/cache
        QT_QPA_PLATFORM=offscreen QT_QPA_PLATFORMTHEME=generic XDG_CURRENT_DESKTOP=generic
        ${DBUS_RUN_SESSION} -- $<TARGET_FILE:system_theme_icon_provider_tests>)
set_tests_properties(system_theme_icon_provider_tests PROPERTIES TIMEOUT 20)

# Native uv hit-test acceptance uses the same fixture and pointer driver but
# loads Main.qml directly, so it maps one application window and no QuickTest host.
qt_add_executable(uv_single_window_wayland_acceptance ../../tests/qtquick_test_main.cpp)
target_link_libraries(uv_single_window_wayland_acceptance PRIVATE
    Qt6::QuickTest Qt6::Quick Qt6::Qml Qt6::Gui Qt6::QuickControls2 Qt6::Test
    pacman_inventory_adapter pacman_update_worker_support
)
target_compile_definitions(uv_single_window_wayland_acceptance PRIVATE
    COSMOS_WORKSPACE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/../.."
    COSMOS_UV_NATIVE_ACCEPTANCE=1
    PACMAN_PROCESS_FIXTURE="$<TARGET_FILE:pacman_process_fixture>"
    PACMAN_WORKER_PRODUCTION="$<TARGET_FILE:pacman_update_worker>"
    PACMAN_WORKER_FIXTURE="$<TARGET_FILE:pacman_update_worker_fixture>"
    PACMAN_WORKER_BROKER_TEST="$<TARGET_FILE:pacman_update_worker_session_test_fixture>"
    PACMAN_BROKER_FIXTURE="$<TARGET_FILE:pacman_update_broker_fixture>"
)
add_dependencies(uv_single_window_wayland_acceptance pacman_process_fixture pacman_update_worker
    pacman_update_worker_fixture pacman_update_worker_session_test_fixture
    pacman_update_broker_fixture)
qt_add_executable(workbench_layout_persistence_tests ../../tests/workbench_layout_persistence_tests.cpp)
target_link_libraries(workbench_layout_persistence_tests PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick)
target_compile_definitions(workbench_layout_persistence_tests PRIVATE
    WORKBENCH_LAYOUT_PERSISTENCE_PROBE="${CMAKE_CURRENT_SOURCE_DIR}/../../tests/qml/workbench_layout_persistence_probe.qml"
)
add_test(NAME workbench_layout_persistence_roundtrip
    COMMAND ${CMAKE_COMMAND} -E env
        --unset=DISPLAY --unset=WAYLAND_DISPLAY --unset=WAYLAND_SOCKET
        --unset=XDG_SESSION_TYPE --unset=XDG_SESSION_DESKTOP --unset=DESKTOP_SESSION
        --unset=DBUS_SESSION_BUS_ADDRESS --unset=DBUS_STARTER_ADDRESS
        --unset=DBUS_STARTER_BUS_TYPE
        XDG_RUNTIME_DIR=${COSMOS_TEST_RUNTIME_ROOT}
        TMPDIR=${COSMOS_TEST_TMP_ROOT}
        DBUS_SYSTEM_BUS_ADDRESS=unix:path=${COSMOS_ISOLATED_TEST_ROOT}/layout/no-system-bus.sock
        XDG_CONFIG_HOME=${COSMOS_ISOLATED_TEST_ROOT}/layout/config
        XDG_DATA_HOME=${COSMOS_ISOLATED_TEST_ROOT}/layout/data
        XDG_CACHE_HOME=${COSMOS_ISOLATED_TEST_ROOT}/layout/cache
        TZ=UTC QT_QPA_PLATFORM=offscreen QT_QPA_PLATFORMTHEME=generic
        XDG_CURRENT_DESKTOP=generic
        ${DBUS_RUN_SESSION} -- $<TARGET_FILE:workbench_layout_persistence_tests>)
set_tests_properties(workbench_layout_persistence_roundtrip PROPERTIES TIMEOUT 30)

install(TARGETS cosmos_software_version_manager pacman_update_worker
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(PROGRAMS ../../packaging/cosmos DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES
    ../../packaging/cosmos-software-version-manager.desktop
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES
    assets/nav/brand_mark.png
    DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/48x48/apps"
    RENAME cosmos-software-version-manager.png)
install(FILES
    AgentCliPage.qml
    LightMotes.qml
    MagicCore.qml
    Main.qml
    WorkbenchLayoutStore.qml
    WorkbenchOrbitNode.qml
    logic.js
    DESTINATION "${COSMOS_GUI_QML_INSTALL_DIR}")
# Keep the installed asset bundle tied to QML's current static and dynamic
# references. Candidate and retired source assets stay in the workspace for
# review, but are not copied into the production install by a broad glob.
install(FILES
    assets/logos/copilot-primer-24.svg
    assets/logos/openai-codex-app.png
    assets/logos/claude-code-local.svg
    assets/logos/BRAND-NOTICES.md
    assets/logos/Git-Icon-1788C.svg
    assets/logos/python-logo-only.svg
    assets/logos/jsIconGreen.svg
    assets/logos/mnemon-official.svg
    assets/logos/zamak-official.png
    assets/logos/antigravity-cli-local.svg
    assets/logos/software-package-fallback.svg
    assets/logos/npm-square-white-mark.svg
    assets/logos/npm-wordmark-white.svg
    DESTINATION "${COSMOS_GUI_QML_INSTALL_DIR}/assets/logos")
install(FILES
    assets/floating-city-background-highres.png
    assets/floating-city-railing-restored-20261203.png
    assets/floating-city-v3-frosted-scene.png
    assets/magic-cube-v3-blender-core-v4.png
    assets/magic-cube-v3-reference-glow.png
    assets/magic-cube-v3-thin-flow-20261204.png
    assets/petal-v4-clean-272.png
    assets/workbench-foreground-railing-20261205.png
    assets/workbench-railing-continuation-20261205.png
    DESTINATION "${COSMOS_GUI_QML_INSTALL_DIR}/assets")
install(FILES
    assets/hero/cat-pose-registered-20261203.png
    assets/hero/heroine-head-visible-restoration-20261203.png
    assets/hero/dress-train-reference-restoration-20261203.png
    DESTINATION "${COSMOS_GUI_QML_INSTALL_DIR}/assets/hero")
install(FILES
    assets/catalog/reference-crops/app_icon_claude_code_reference_crop.png
    assets/catalog/reference-crops/app_icon_cursor_reference_crop.png
    assets/catalog/reference-crops/app_icon_git_reference_crop.png
    assets/catalog/reference-crops/app_icon_nodejs_reference_crop.png
    assets/catalog/reference-crops/app_icon_python_reference_crop.png
    DESTINATION "${COSMOS_GUI_QML_INSTALL_DIR}/assets/catalog/reference-crops")
install(FILES
    assets/nav/brand_mark.png
    assets/nav/nav_icon_workbench.svg
    assets/nav/nav_icon_workbench_active.svg
    DESTINATION "${COSMOS_GUI_QML_INSTALL_DIR}/assets/nav")
install(FILES
    assets/orbit-icons/node_agent_orb_clean_20261202.png
    assets/orbit-icons/node_flatpak_orb_clean_alpha_20261203.png
    assets/orbit-icons/node_gear_orb_clean_20261203.png
    assets/orbit-icons/node_mise_orb_clean_20261202.png
    assets/orbit-icons/node_npm_orb_clean_alpha_20261203.png
assets/orbit-icons/node_pacman_orb_clean_20261203.png
    assets/orbit-icons/node_python_orb_clean_20261202.png
    DESTINATION "${COSMOS_GUI_QML_INSTALL_DIR}/assets/orbit-icons")


set_source_files_properties(AgentCliPage.qml PROPERTIES HEADER_FILE_ONLY TRUE)
target_sources(cosmos_software_version_manager PRIVATE AgentCliPage.qml)
target_sources(cosmos_native_wayland_acceptance PRIVATE AgentCliPage.qml)
target_sources(software_model_broker_e2e PRIVATE AgentCliPage.qml)
target_sources(workbench_interaction_tests PRIVATE AgentCliPage.qml)
target_sources(uv_single_window_wayland_acceptance PRIVATE AgentCliPage.qml)
