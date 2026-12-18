# These cases require neither a GPU nor a display server.
function(expect_failure expected)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE status OUTPUT_VARIABLE output
    ERROR_VARIABLE error TIMEOUT 10)
  if("${status}" STREQUAL "0" OR NOT "${output}${error}" MATCHES "${expected}")
    message(FATAL_ERROR "Expected failure matching '${expected}', got '${status}': ${output}${error}")
  endif()
endfunction()

execute_process(COMMAND "${APP}" --help RESULT_VARIABLE status OUTPUT_VARIABLE help TIMEOUT 10)
if(NOT "${status}" STREQUAL "0" OR NOT help MATCHES "--wayland-root" OR NOT help MATCHES "--output NAME"
   OR NOT help MATCHES "--screensaver" OR NOT help MATCHES "--window-id" OR NOT help MATCHES "ctl \\[options\\]")
  message(FATAL_ERROR "Command-line help does not describe desktop, screensaver, and control options")
endif()
execute_process(COMMAND "${APP}" ctl --help RESULT_VARIABLE status OUTPUT_VARIABLE ctl_help TIMEOUT 10)
if(NOT "${status}" STREQUAL "0" OR NOT ctl_help MATCHES "biome set" OR NOT ctl_help MATCHES "sound volume"
   OR NOT ctl_help MATCHES "sound theme")
  message(FATAL_ERROR "Control CLI help missing expected commands: ${ctl_help}")
endif()
execute_process(COMMAND "${APP}" ctl status --socket "${CMAKE_CURRENT_BINARY_DIR}/no-such-tank.sock"
                RESULT_VARIABLE status OUTPUT_VARIABLE ctl_out ERROR_VARIABLE ctl_err TIMEOUT 10)
if(NOT "${status}" STREQUAL "2")
  message(FATAL_ERROR "Expected ctl exit code 2 when no server is running, got '${status}': ${ctl_out}${ctl_err}")
endif()
expect_failure("Expected acoustic or synthesizer" "${APP}" ctl sound theme music)
expect_failure("Choose either --root" "${APP}" --root --wayland-root)
expect_failure("Choose only one of --root" "${APP}" --root --window-id 0x1234)
expect_failure("Invalid X11 window ID" "${APP}" --window-id not-a-number)
expect_failure("Instance name must contain" "${APP}" --instance ../bad)
expect_failure("--output requires --wayland-root" "${APP}" --output DP-1)
expect_failure("Missing value for --output" "${APP}" --wayland-root --output)
expect_failure("--screensaver cannot be combined" "${APP}" --screensaver --simulate 1)
execute_process(COMMAND "${APP}" --biome random --simulate 0.1 RESULT_VARIABLE status
                OUTPUT_VARIABLE rnd_out ERROR_VARIABLE rnd_err TIMEOUT 10)
if(NOT "${status}" STREQUAL "0" OR NOT rnd_out MATCHES "Simulation:")
  message(FATAL_ERROR "--biome random simulation failed: ${rnd_out}${rnd_err}")
endif()
execute_process(COMMAND "${APP}" --biome kelp_forest --simulate 0.2 RESULT_VARIABLE status
                OUTPUT_VARIABLE kelp ERROR_VARIABLE error TIMEOUT 10)
if(NOT "${status}" STREQUAL "0" OR NOT kelp MATCHES "LANTERN SHOAL: 80")
  message(FATAL_ERROR "Kelp Forest CLI did not load its default shoals: ${kelp}${error}")
endif()
execute_process(COMMAND "${APP}" --biome mangrove_roots --simulate 0.2 RESULT_VARIABLE status
                OUTPUT_VARIABLE roots ERROR_VARIABLE error TIMEOUT 10)
if(NOT "${status}" STREQUAL "0" OR NOT roots MATCHES "LANTERN SHOAL: 104")
  message(FATAL_ERROR "Mangrove nursery CLI failed: ${roots}${error}")
endif()
execute_process(COMMAND "${APP}" --biome whale_fall --simulate 0.2 RESULT_VARIABLE status
                OUTPUT_VARIABLE whale ERROR_VARIABLE error TIMEOUT 10)
if(NOT "${status}" STREQUAL "0" OR NOT whale MATCHES "VESPERA SQUID: 2")
  message(FATAL_ERROR "Whale Fall CLI failed: ${whale}${error}")
endif()
expect_failure("Desktop background modes cannot be combined" "${APP}" --wayland-root --simulate 1)
expect_failure("Desktop background modes cannot be combined" "${APP}" --wayland-root --render unused.ppm)
if(WAYLAND_ENABLED)
  # An absolute, nonexistent socket avoids touching the developer's desktop session.
  expect_failure("Cannot connect to Wayland" "${CMAKE_COMMAND}" -E env --unset=WAYLAND_SOCKET
    "WAYLAND_DISPLAY=${CMAKE_CURRENT_BINARY_DIR}/absent-wayland-test-socket"
    "${APP}" --wayland-root --output DP-1)
else()
  expect_failure("Wayland desktop support was not built" "${APP}" --wayland-root --output DP-1)
endif()
