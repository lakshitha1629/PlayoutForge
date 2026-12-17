include(FetchContent)

# GoogleTest is a test-only dependency: it is downloaded at configure time when
# PLAYOUTFORGE_BUILD_TESTS is ON and is never linked into or installed with the plugin.
FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/releases/download/v1.17.0/googletest-1.17.0.tar.gz
  URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

include(GoogleTest)

add_executable(playoutforge-unit-tests)
target_sources(
  playoutforge-unit-tests
  PRIVATE
    unit/core/item_transport_test.cpp
    unit/core/logger_test.cpp
    unit/core/media_library_test.cpp
    unit/core/playback_controller_test.cpp
    unit/core/playlist_history_test.cpp
    unit/core/playlist_storage_test.cpp
    unit/core/playlist_test.cpp
    unit/core/result_test.cpp
    unit/core/retry_policy_test.cpp
    unit/core/schedule_test.cpp
    unit/core/settings_test.cpp
)
target_link_libraries(playoutforge-unit-tests PRIVATE PlayoutForge::core GTest::gtest_main)
set_target_properties(playoutforge-unit-tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)

gtest_discover_tests(playoutforge-unit-tests DISCOVERY_MODE PRE_TEST)
