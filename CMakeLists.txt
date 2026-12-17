cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" OFF)
option(ENABLE_QT "Use Qt functionality" OFF)
option(PLAYOUTFORGE_BUILD_TESTS "Build PlayoutForge unit tests" OFF)

include(compilerconfig)
include(defaults)
include(helpers)

add_subdirectory(src/core)

add_library(${CMAKE_PROJECT_NAME} MODULE)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE PlayoutForge::core)

# PlayoutForge code targets C++20; the vendored template modules default to C++17.
set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)

find_package(libobs REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs)

if(ENABLE_FRONTEND_API)
  find_package(obs-frontend-api REQUIRED)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::obs-frontend-api)
endif()

if(ENABLE_QT)
  find_package(Qt6 COMPONENTS Widgets Core)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Core Qt6::Widgets)
  target_compile_options(
    ${CMAKE_PROJECT_NAME}
    PRIVATE $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-quoted-include-in-framework-header -Wno-comma>
  )
  set_target_properties(
    ${CMAKE_PROJECT_NAME}
    PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON
  )
endif()

target_sources(
  ${CMAKE_PROJECT_NAME}
  PRIVATE
    src/plugin-main.cpp
    src/manager-window.cpp
    src/manager-window.hpp
    src/media-clip.cpp
    src/media-clip.hpp
    src/media-inspector.cpp
    src/media-inspector.hpp
    src/media-library-model.cpp
    src/media-library-model.hpp
    src/obs-actions.cpp
    src/obs-actions.hpp
    src/obs-log-sink.cpp
    src/obs-log-sink.hpp
    src/obs-media-player.cpp
    src/obs-media-player.hpp
    src/player-source.cpp
    src/player-source.hpp
    src/playlist-document.cpp
    src/playlist-document.hpp
    src/playlist-editor.cpp
    src/playlist-editor.hpp
    src/playlist-view.cpp
    src/playlist-view.hpp
    src/playoutforge-dock.cpp
    src/playoutforge-dock.hpp
    src/preview-display.cpp
    src/preview-display.hpp
    src/preview-engine.cpp
    src/preview-engine.hpp
    src/preview-panel.cpp
    src/preview-panel.hpp
    src/schedule-dialog.cpp
    src/schedule-dialog.hpp
    src/stream-guardian.cpp
    src/stream-guardian.hpp
    src/ui-helpers.hpp
)
target_compile_definitions(
  ${CMAKE_PROJECT_NAME}
  PRIVATE PLUGIN_AUTHOR="${PLUGIN_AUTHOR}" PLUGIN_WEBSITE="${PLUGIN_WEBSITE}"
)

# Media inspection uses the Windows Shell property system and thumbnail providers.
if(OS_WINDOWS)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE ole32 shell32 propsys)
endif()

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})

# OBS Studio 32+ reads the plugin ID and version for its Plugin Manager from data/manifest.json.
string(JSON PLUGIN_DISPLAY_NAME GET ${buildspec} displayName)
configure_file(src/manifest.json.in "${CMAKE_CURRENT_BINARY_DIR}/manifest.json" @ONLY)
target_add_resource(${CMAKE_PROJECT_NAME} "${CMAKE_CURRENT_BINARY_DIR}/manifest.json")

if(PLAYOUTFORGE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
