cmake_minimum_required(VERSION 3.24)
project(sideways VERSION 0.1.0 LANGUAGES C)

include(CTest)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
find_package(Vulkan REQUIRED)

find_program(GLSLC glslc REQUIRED)
set(SHADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
set(SHADER_OUT "${CMAKE_CURRENT_BINARY_DIR}/shaders")
file(MAKE_DIRECTORY "${SHADER_OUT}")

foreach(SHADER sprite.vert sprite.frag)
  add_custom_command(
    OUTPUT "${SHADER_OUT}/${SHADER}.spv"
    COMMAND "${GLSLC}" "${SHADER_DIR}/${SHADER}" -o "${SHADER_OUT}/${SHADER}.spv"
    DEPENDS "${SHADER_DIR}/${SHADER}"
    VERBATIM)
  list(APPEND SHADER_BINARIES "${SHADER_OUT}/${SHADER}.spv")
endforeach()
add_custom_target(shaders ALL DEPENDS ${SHADER_BINARIES})

add_executable(sideways
  src/main.c
  src/game.c
  src/renderer_vk.c)
add_dependencies(sideways shaders)
target_include_directories(sideways PRIVATE src)
target_link_libraries(sideways PRIVATE PkgConfig::SDL2 Vulkan::Vulkan m)
target_compile_definitions(sideways PRIVATE SHADER_PATH="${SHADER_OUT}")
target_compile_options(sideways PRIVATE -Wall -Wextra -Wpedantic)

if(APPLE)
  target_link_options(sideways PRIVATE -Wl,-rpath,/opt/homebrew/lib)
endif()

if(BUILD_TESTING)
  add_executable(game_tests tests/game_test.c src/game.c)
  target_include_directories(game_tests PRIVATE src)
  target_link_libraries(game_tests PRIVATE m)
  target_compile_options(game_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME game_simulation COMMAND game_tests)
endif()
