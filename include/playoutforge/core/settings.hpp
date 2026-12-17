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

#include <playoutforge/core/result.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace playoutforge::core {

// User preferences. Unknown or missing fields fall back to defaults, so
// settings files from older versions keep loading.
struct Settings {
	// Continue the playlist from where it was when OBS closed.
	bool resume_on_startup = false;

	// Stream Guardian
	bool restart_stream_on_failure = false;
	int restart_max_attempts = 5;
	int restart_initial_delay_seconds = 5;
	// Scene to switch to when nothing in the playlist can be played (empty = none).
	std::string fallback_scene;

	friend bool operator==(const Settings &, const Settings &) = default;
};

// Clamps numeric settings to safe ranges.
Settings sanitized(Settings settings);

std::string serialize_settings(const Settings &settings);
Result<Settings> deserialize_settings(std::string_view json);
Result<void> save_settings(const std::filesystem::path &file, const Settings &settings);
Result<Settings> load_settings(const std::filesystem::path &file);

// Playback position saved periodically so playout can resume after a restart.
struct PlayoutState {
	std::string item_id;
	std::int64_t position_ms = 0;
	bool playing = false;
	// Seconds since the epoch up to which scheduled events have been handled (0 = unknown).
	std::int64_t schedule_handled_until = 0;

	friend bool operator==(const PlayoutState &, const PlayoutState &) = default;
};

std::string serialize_playout_state(const PlayoutState &state);
Result<PlayoutState> deserialize_playout_state(std::string_view json);
Result<void> save_playout_state(const std::filesystem::path &file, const PlayoutState &state);
Result<PlayoutState> load_playout_state(const std::filesystem::path &file);

} // namespace playoutforge::core
