cmake_minimum_required(VERSION 3.24)
project(Kukla VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(KUKLA_BUILD_EDITOR "Build the desktop editor (SDL3 + Dear ImGui)" ON)

include(FetchContent)
FetchContent_Declare(json
  GIT_REPOSITORY https://github.com/nlohmann/json.git
  GIT_TAG v3.12.0 GIT_SHALLOW ON)
FetchContent_MakeAvailable(json)

if(MSVC)
  set(KUKLA_WARNINGS /W4)
else()
  set(KUKLA_WARNINGS -Wall -Wextra)
endif()

# Engine-independent core: no window, no graphics API.
add_library(kukla_core STATIC core/skeleton.cpp core/document.cpp core/player.cpp core/lint.cpp core/mesh.cpp core/mirror.cpp core/physics.cpp)
target_include_directories(kukla_core PUBLIC core)
target_link_libraries(kukla_core PUBLIC nlohmann_json::nlohmann_json)
target_compile_options(kukla_core PRIVATE ${KUKLA_WARNINGS})

add_executable(kukla-cli cli/main.cpp)
target_link_libraries(kukla-cli PRIVATE kukla_core)
target_compile_options(kukla-cli PRIVATE ${KUKLA_WARNINGS})

enable_testing()
add_executable(core_tests tests/core_tests.cpp)
target_link_libraries(core_tests PRIVATE kukla_core)
add_test(NAME core COMMAND core_tests)
add_executable(player_tests tests/player_tests.cpp)
target_link_libraries(player_tests PRIVATE kukla_core)
add_test(NAME player COMMAND player_tests)

if(KUKLA_BUILD_EDITOR)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.4.22 GIT_SHALLOW ON)
  FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.93.1-docking GIT_SHALLOW ON)
  FetchContent_MakeAvailable(SDL3 imgui)
  find_package(OpenGL REQUIRED)

  add_library(imgui_sdl3 STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
  target_include_directories(imgui_sdl3 SYSTEM PUBLIC
    ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
  target_link_libraries(imgui_sdl3 PUBLIC SDL3::SDL3-static OpenGL::GL)

  add_library(kukla_ui STATIC editor/agent.cpp editor/editor.cpp editor/images.cpp editor/layers.cpp editor/platform.cpp)
  target_include_directories(kukla_ui PUBLIC editor)
  target_link_libraries(kukla_ui PUBLIC kukla_core imgui_sdl3)
  target_compile_options(kukla_ui PRIVATE ${KUKLA_WARNINGS})
  target_compile_definitions(kukla_ui PUBLIC GL_SILENCE_DEPRECATION)

  add_executable(Kukla MACOSX_BUNDLE editor/main.cpp)
  target_link_libraries(Kukla PRIVATE kukla_ui)
  set_target_properties(Kukla PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER "dev.kukla.editor"
    MACOSX_BUNDLE_BUNDLE_NAME "Kukla"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")

  add_executable(editor_tests tests/editor_tests.cpp)
  target_link_libraries(editor_tests PRIVATE kukla_ui)
  target_compile_definitions(editor_tests PRIVATE KUKLA_FAKE_CLAUDE="${CMAKE_SOURCE_DIR}/tests/fake_claude.py")
  add_dependencies(editor_tests kukla-mcp)
  add_test(NAME editor COMMAND editor_tests)

  add_executable(kukla-mcp mcp/main.cpp)
  target_link_libraries(kukla-mcp PRIVATE kukla_ui)
  target_compile_options(kukla-mcp PRIVATE ${KUKLA_WARNINGS})
  # The chat panel starts the server that sits next to the editor.
  add_dependencies(Kukla kukla-mcp)
  add_custom_command(TARGET Kukla POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    $<TARGET_FILE:kukla-mcp> $<TARGET_FILE_DIR:Kukla>)
  # The runtime on its own, as a game would use it.
  add_executable(kukla-demo demo/main.cpp)
  target_link_libraries(kukla-demo PRIVATE kukla_core SDL3::SDL3-static)
  target_compile_options(kukla-demo PRIVATE ${KUKLA_WARNINGS})

  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_FOUND)
    add_test(NAME mcp COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/mcp_test.py
      $<TARGET_FILE:kukla-mcp> ${CMAKE_SOURCE_DIR}/examples)
  endif()
endif()
