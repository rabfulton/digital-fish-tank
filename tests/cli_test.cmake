# These cases require neither a GPU nor a display server.
function(expect_failure expected)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE status OUTPUT_VARIABLE output
    ERROR_VARIABLE error TIMEOUT 10)
  if("${status}" STREQUAL "0" OR NOT "${output}${error}" MATCHES "${expected}")
    message(FATAL_ERROR "Expected failure matching '${expected}', got '${status}': ${output}${error}")
  endif()
endfunction()

execute_process(COMMAND "${APP}" --help RESULT_VARIABLE status OUTPUT_VARIABLE help TIMEOUT 10)
if(NOT "${status}" STREQUAL "0" OR NOT help MATCHES "--wayland-root" OR NOT help MATCHES "--output NAME")
  message(FATAL_ERROR "Command-line help does not describe the Wayland desktop options")
endif()
expect_failure("Choose either --root" "${APP}" --root --wayland-root)
expect_failure("--output requires --wayland-root" "${APP}" --output DP-1)
expect_failure("Missing value for --output" "${APP}" --wayland-root --output)
execute_process(COMMAND "${APP}" --biome kelp_forest --simulate 0.2 RESULT_VARIABLE status
                OUTPUT_VARIABLE kelp ERROR_VARIABLE error TIMEOUT 10)
if(NOT "${status}" STREQUAL "0" OR NOT kelp MATCHES "LANTERN SHOAL: 80")
  message(FATAL_ERROR "Kelp Forest CLI did not load its default shoals: ${kelp}${error}")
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
