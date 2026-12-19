# Exercise the actual archive from an unrelated working directory without MSYS2.
file(GLOB archives "dist/*-windows-x86_64.zip")
list(LENGTH archives count)
if(NOT count EQUAL 1)
  message(FATAL_ERROR "Expected one Windows ZIP, got ${archives}")
endif()
list(GET archives 0 archive)
get_filename_component(folder "${archive}" NAME_WLE)
set(check "${CMAKE_CURRENT_BINARY_DIR}/${BUILD_DIR}/package check")
set(root "${check}/${folder}")
file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${check}")
file(GLOB shaders "${BUILD_DIR}/shaders/*.spv")
foreach(shader IN LISTS shaders)
  get_filename_component(name "${shader}" NAME)
  file(SHA256 "${shader}" original)
  file(SHA256 "${root}/shaders/${name}" installed)
  if(NOT original STREQUAL installed)
    message(FATAL_ERROR "Incorrect packaged shader ${name}")
  endif()
endforeach()
foreach(asset IN ITEMS SDL2.dll SDL2_ttf.dll vulkan-1.dll data/whale_fall.mesh
    shaders/world.frag.spv fonts/DejaVuSans.ttf fonts/DejaVuSerif.ttf fonts/DejaVuSansMono.ttf
    fonts/LICENSE LICENSE)
  if(NOT EXISTS "${root}/${asset}")
    message(FATAL_ERROR "Missing Windows package file: ${asset}")
  endif()
endforeach()

set(ENV{PATH} "$ENV{SystemRoot}/System32;$ENV{SystemRoot}")
set(app "${root}/digital-fish-tank.exe")
execute_process(COMMAND "${app}" --help WORKING_DIRECTORY "${check}"
  COMMAND_ERROR_IS_FATAL ANY TIMEOUT 30)
execute_process(COMMAND "${app}" --biome whale_fall --preview preview.ppm --seconds 0
  WORKING_DIRECTORY "${check}" COMMAND_ERROR_IS_FATAL ANY TIMEOUT 60
  ERROR_VARIABLE errors ECHO_ERROR_VARIABLE)
file(SIZE "${check}/preview.ppm" bytes)
if(bytes LESS 1 OR errors MATCHES "Missing or invalid whale_fall.mesh")
  message(FATAL_ERROR "Windows package preview failed: ${errors}")
endif()
