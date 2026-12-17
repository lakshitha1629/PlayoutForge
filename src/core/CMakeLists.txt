# Shared application core. Must not depend on libobs or Qt, so that it can be
# reused by the standalone desktop application and tested in isolation.

include(FetchContent)

# nlohmann/json (MIT): header-only JSON support for playlist persistence.
FetchContent_Declare(
  nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(nlohmann_json)

add_library(playoutforge-core STATIC)
add_library(PlayoutForge::core ALIAS playoutforge-core)

target_sources(
  playoutforge-core
  PRIVATE
    file_io.cpp
    file_io.hpp
    item_transport.cpp
    logger.cpp
    media_library.cpp
    playback_controller.cpp
    playlist.cpp
    playlist_history.cpp
    playlist_storage.cpp
    result.cpp
    retry_policy.cpp
    schedule.cpp
    settings.cpp
  PUBLIC
    FILE_SET HEADERS
    BASE_DIRS "${PROJECT_SOURCE_DIR}/include"
    FILES
      "${PROJECT_SOURCE_DIR}/include/playoutforge/core/item_transport.hpp"
      "${PROJECT_SOURCE_DIR}/include/playoutforge/core/logger.hpp"
      "${PROJECT_SOURCE_DIR}/include/playoutforge/core/media_library.hpp"
      "${PROJECT_SOURCE_DIR}/include/playoutforge/core/playback_controller.hpp"
      "${PROJECT_SOURCE_DIR}/include/playoutforge/core/playlist.hpp"
      "${PROJECT_SOURCE_DIR}/include/playoutforge/core/playlist_history.hpp"
      "${PROJECT_SOURCE_DIR}/include/playoutforge/core/playlist_storage.hpp"
      "${PROJECT_SOURCE_DIR}/include/playoutforge/core/result.hpp"
      "${PROJECT_SOURCE_DIR}/include/playoutforge/core/retry_policy.hpp"
      "${PROJECT_SOURCE_DIR}/include/playoutforge/core/schedule.hpp"
      "${PROJECT_SOURCE_DIR}/include/playoutforge/core/settings.hpp"
)

target_link_libraries(playoutforge-core PRIVATE nlohmann_json::nlohmann_json)
target_compile_features(playoutforge-core PUBLIC cxx_std_20)
set_target_properties(playoutforge-core PROPERTIES CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON)
