if(NOT DEFINED BROKER_BUILD_DIR OR NOT DEFINED SOURCE_ROOT OR NOT DEFINED STAGE_BASE
   OR NOT DEFINED STAT_EXECUTABLE OR NOT DEFINED INSTALL_PREFIX
   OR NOT DEFINED INSTALL_LIBEXECDIR OR NOT DEFINED EXPECT_BROKER_INSTALL)
    message(FATAL_ERROR "System Broker install contract test is missing an input")
endif()

if(NOT DEFINED BUILD_CONFIG OR BUILD_CONFIG STREQUAL "")
    set(BUILD_CONFIG Release)
endif()

# Makefile generators can require CMakeRelink binaries for the install RPATH.
# Ninja does not generate a preinstall target. Always test the staged install.
load_cache("${BROKER_BUILD_DIR}" READ_WITH_PREFIX built_ CMAKE_GENERATOR)
if(built_CMAKE_GENERATOR MATCHES "Makefiles")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${BROKER_BUILD_DIR}"
                --config "${BUILD_CONFIG}" --target preinstall
        RESULT_VARIABLE preinstall_result
        OUTPUT_VARIABLE preinstall_output
        ERROR_VARIABLE preinstall_error)
    if(NOT preinstall_result EQUAL 0)
        message(FATAL_ERROR "Preinstall relink preparation failed: ${preinstall_output}${preinstall_error}")
    endif()
endif()

string(RANDOM LENGTH 10 ALPHABET 0123456789abcdef stage_nonce)
set(stage_root "${STAGE_BASE}/system-broker-install-contract-${stage_nonce}")
set(stage_dest "${stage_root}/dest")
file(MAKE_DIRECTORY "${stage_dest}")

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "DESTDIR=${stage_dest}"
            "${CMAKE_COMMAND}" --install "${BROKER_BUILD_DIR}"
    RESULT_VARIABLE install_result
    OUTPUT_VARIABLE install_output
    ERROR_VARIABLE install_error)

if(NOT install_result EQUAL 0)
    message(FATAL_ERROR "Staged install failed: ${install_output}${install_error}")
endif()

if(NOT EXPECT_BROKER_INSTALL)
    file(GLOB_RECURSE staged_files LIST_DIRECTORIES FALSE "${stage_dest}/*")
    foreach(path IN LISTS staged_files)
        get_filename_component(name "${path}" NAME)
        if(name MATCHES "pacman_update_broker|SoftwareVersionManager1|SoftwareVersionManager.policy")
            message(FATAL_ERROR "Default install unexpectedly packaged privileged Broker artifact: ${path}")
        endif()
    endforeach()
    file(REMOVE_RECURSE "${stage_root}")
    return()
endif()

if(NOT INSTALL_PREFIX STREQUAL "/usr")
    message(FATAL_ERROR "Enabled system Broker package was not configured for /usr")
endif()

set(staged_usr "${stage_dest}/usr")
set(broker "${staged_usr}/${INSTALL_LIBEXECDIR}/cosmos-software-version-manager/pacman_update_broker")
set(service "${staged_usr}/share/dbus-1/system-services/org.cosmos.SoftwareVersionManager1.service")
set(bus_policy "${staged_usr}/share/dbus-1/system.d/org.cosmos.SoftwareVersionManager1.conf")
set(polkit_action "${staged_usr}/share/polkit-1/actions/org.cosmos.SoftwareVersionManager.policy")

foreach(path IN ITEMS "${broker}" "${service}" "${bus_policy}" "${polkit_action}")
    if(NOT EXISTS "${path}" OR IS_SYMLINK "${path}")
        message(FATAL_ERROR "Expected regular staged deployment file is missing or a symlink: ${path}")
    endif()
endforeach()

function(assert_staged_mode path expected)
    execute_process(COMMAND "${STAT_EXECUTABLE}" -c %a "${path}"
        RESULT_VARIABLE status OUTPUT_VARIABLE mode ERROR_VARIABLE error)
    string(STRIP "${mode}" mode)
    if(NOT status EQUAL 0 OR NOT mode STREQUAL expected)
        message(FATAL_ERROR "Unexpected staged mode for ${path}: ${mode}; expected ${expected}; ${error}")
    endif()
endfunction()

assert_staged_mode("${broker}" 755)
assert_staged_mode("${service}" 644)
assert_staged_mode("${bus_policy}" 644)
assert_staged_mode("${polkit_action}" 644)
assert_staged_mode("${staged_usr}/${INSTALL_LIBEXECDIR}/cosmos-software-version-manager" 755)
assert_staged_mode("${staged_usr}/share/dbus-1/system-services" 755)
assert_staged_mode("${staged_usr}/share/dbus-1/system.d" 755)
assert_staged_mode("${staged_usr}/share/polkit-1/actions" 755)

file(READ "${service}" service_content)
set(expected_exec "Exec=/usr/${INSTALL_LIBEXECDIR}/cosmos-software-version-manager/pacman_update_broker")
string(FIND "${service_content}" "${expected_exec}" exec_position)
if(exec_position EQUAL -1 OR NOT service_content MATCHES "User=root")
    message(FATAL_ERROR "D-Bus activation path/identity differs from the staged Broker binary")
endif()

file(READ "${bus_policy}" bus_policy_content)
file(READ "${polkit_action}" polkit_content)
file(READ "${SOURCE_ROOT}/src/core/pacman/system_update_broker.hpp" broker_header)
set(action_id "org.cosmos.SoftwareVersionManager.system-update")
foreach(content IN ITEMS "${bus_policy_content}" "${polkit_content}" "${broker_header}")
    string(FIND "${content}" "${action_id}" action_position)
    if(content STREQUAL "${polkit_content}" OR content STREQUAL "${broker_header}")
        if(action_position EQUAL -1)
            message(FATAL_ERROR "Polkit action ID is inconsistent between Broker and staged policy")
        endif()
    endif()
endforeach()
if(NOT bus_policy_content MATCHES "<policy user=\"root\">[\n\r ]+<allow own=\"org\\.cosmos\\.SoftwareVersionManager1\"/>")
    message(FATAL_ERROR "D-Bus policy does not restrict ownership of the Broker name to root")
endif()

file(GLOB_RECURSE packaged_files LIST_DIRECTORIES FALSE "${staged_usr}/*")
foreach(path IN LISTS packaged_files)
    get_filename_component(name "${path}" NAME)
    if(name MATCHES "fixture|_tests?$|test_provider|test_worker")
        message(FATAL_ERROR "Test-only capability leaked into Broker package staging: ${path}")
    endif()
endforeach()

# A later cmake --install --prefix must not silently relocate fixed D-Bus,
# Polkit, and Exec paths away from the prefix embedded at configure time.
set(override_dest "${stage_root}/override")
file(MAKE_DIRECTORY "${override_dest}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "DESTDIR=${override_dest}"
            "${CMAKE_COMMAND}" --install "${BROKER_BUILD_DIR}" --prefix /usr/local
    RESULT_VARIABLE override_result
    OUTPUT_VARIABLE override_output
    ERROR_VARIABLE override_error)
if(override_result EQUAL 0)
    message(FATAL_ERROR "System Broker install accepted a mismatched --prefix override")
endif()
file(GLOB_RECURSE override_files LIST_DIRECTORIES FALSE "${override_dest}/*")
foreach(path IN LISTS override_files)
    get_filename_component(name "${path}" NAME)
    if(name MATCHES "pacman_update_broker|SoftwareVersionManager1|SoftwareVersionManager.policy")
        message(FATAL_ERROR "Prefix override partially installed a Broker artifact: ${path}")
    endif()
endforeach()

file(REMOVE_RECURSE "${stage_root}")
