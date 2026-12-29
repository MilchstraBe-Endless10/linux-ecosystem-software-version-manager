# CTest integration regression for GUI-ASSET-QA-001.
# Launches the real gui_asset_qa CLI on a generated 1x1 PPM image without
# source/license registration and verifies that provenance is reported as
# unverified and the process exits non-zero.

if(NOT DEFINED GUI_ASSET_QA_EXE)
    message(FATAL_ERROR "GUI_ASSET_QA_EXE is not defined")
endif()

if(NOT DEFINED BUILD_DIR)
    set(BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}")
endif()

set(img_path "${BUILD_DIR}/cli_requires_registration_1x1.ppm")

# Generate a temporary valid 1x1 PPM (P3 ASCII) inside the build directory.
file(WRITE "${img_path}" "P3\n1 1\n255\n255 0 0\n")

execute_process(
    COMMAND "${GUI_ASSET_QA_EXE}" --image "${img_path}" --require-alpha 0
    OUTPUT_VARIABLE cli_stdout
    ERROR_VARIABLE cli_stderr
    RESULT_VARIABLE cli_rc
)

set(cli_output "${cli_stdout}${cli_stderr}")
message(STATUS "cli exit code: ${cli_rc}")
message(STATUS "cli output:\n${cli_output}")

if(cli_rc EQUAL 0)
    message(FATAL_ERROR "CLI must exit non-zero when source/license registration is missing")
endif()

if(NOT cli_output MATCHES "sourceLicense: unverified")
    message(FATAL_ERROR "Expected 'sourceLicense: unverified' in CLI output")
endif()

message(STATUS "cli_requires_registration: PASS")