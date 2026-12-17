/*
PlayoutForge
Copyright (C) 2026 Lakshitha Perera

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#pragma once

#include <playoutforge/core/playlist.hpp>
#include <playoutforge/core/result.hpp>

#include <filesystem>
#include <string>
#include <string_view>

namespace playoutforge::core {

// Current on-disk playlist format version. Older versions must remain
// readable; newer versions are rejected rather than misread.
inline constexpr int playlist_format_version = 1;

std::string serialize_playlist(const Playlist &playlist);
Result<Playlist> deserialize_playlist(std::string_view json);

// Writes atomically: the data goes to a temporary file that then replaces the
// target, so a crash mid-write never leaves a truncated playlist behind.
Result<void> save_playlist(const std::filesystem::path &file, const Playlist &playlist);
Result<Playlist> load_playlist(const std::filesystem::path &file);

// M3U export and import (plain and extended M3U, UTF-8).
std::string export_m3u(const Playlist &playlist);
Result<Playlist> import_m3u(std::string_view text, std::string name, const std::filesystem::path &base_directory = {});

} // namespace playoutforge::core
