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

#include <playoutforge/core/settings.hpp>

#include "file_io.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <type_traits>

namespace playoutforge::core {

namespace {

using json = nlohmann::json;

constexpr int min_restart_attempts = 1;
constexpr int max_restart_attempts = 50;
constexpr int min_restart_delay_seconds = 1;
constexpr int max_restart_delay_seconds = 600;

template<typename T> T value_or(const json &object, const char *key, T fallback)
{
	const auto it = object.find(key);
	if (it == object.end())
		return fallback;
	if constexpr (std::is_same_v<T, bool>) {
		return it->is_boolean() ? it->get<bool>() : fallback;
	} else if constexpr (std::is_same_v<T, int>) {
		return it->is_number_integer() ? it->get<int>() : fallback;
	} else if constexpr (std::is_same_v<T, std::int64_t>) {
		return it->is_number_integer() ? it->get<std::int64_t>() : fallback;
	} else {
		return it->is_string() ? it->get<std::string>() : fallback;
	}
}

Result<json> parse_object(std::string_view text)
{
	json document = json::parse(text, nullptr, false);
	if (document.is_discarded() || !document.is_object())
		return make_error(ErrorCode::parse_error, "file is not a valid JSON object");
	return document;
}

} // namespace

Settings sanitized(Settings settings)
{
	settings.restart_max_attempts =
		std::clamp(settings.restart_max_attempts, min_restart_attempts, max_restart_attempts);
	settings.restart_initial_delay_seconds = std::clamp(settings.restart_initial_delay_seconds,
							    min_restart_delay_seconds, max_restart_delay_seconds);
	return settings;
}

std::string serialize_settings(const Settings &settings)
{
	return json{
		{"version", 1},
		{"resume_on_startup", settings.resume_on_startup},
		{"restart_stream_on_failure", settings.restart_stream_on_failure},
		{"restart_max_attempts", settings.restart_max_attempts},
		{"restart_initial_delay_seconds", settings.restart_initial_delay_seconds},
		{"fallback_scene", settings.fallback_scene},
	}
		.dump(2);
}

Result<Settings> deserialize_settings(std::string_view text)
{
	auto document = parse_object(text);
	if (!document)
		return document.error();

	const json &object = document.value();
	const Settings defaults;
	Settings settings;
	settings.resume_on_startup = value_or(object, "resume_on_startup", defaults.resume_on_startup);
	settings.restart_stream_on_failure =
		value_or(object, "restart_stream_on_failure", defaults.restart_stream_on_failure);
	settings.restart_max_attempts = value_or(object, "restart_max_attempts", defaults.restart_max_attempts);
	settings.restart_initial_delay_seconds =
		value_or(object, "restart_initial_delay_seconds", defaults.restart_initial_delay_seconds);
	settings.fallback_scene = value_or(object, "fallback_scene", defaults.fallback_scene);
	return sanitized(std::move(settings));
}

Result<void> save_settings(const std::filesystem::path &file, const Settings &settings)
{
	return detail::write_file_atomically(file, serialize_settings(settings));
}

Result<Settings> load_settings(const std::filesystem::path &file)
{
	auto text = detail::read_text_file(file);
	if (!text)
		return text.error();
	return deserialize_settings(text.value());
}

std::string serialize_playout_state(const PlayoutState &state)
{
	return json{
		{"version", 1},
		{"item_id", state.item_id},
		{"position_ms", state.position_ms},
		{"playing", state.playing},
		{"schedule_handled_until", state.schedule_handled_until},
	}
		.dump(2);
}

Result<PlayoutState> deserialize_playout_state(std::string_view text)
{
	auto document = parse_object(text);
	if (!document)
		return document.error();

	const json &object = document.value();
	PlayoutState state;
	state.item_id = value_or(object, "item_id", std::string());
	state.position_ms = std::max<std::int64_t>(0, value_or(object, "position_ms", std::int64_t{0}));
	state.playing = value_or(object, "playing", false);
	state.schedule_handled_until =
		std::max<std::int64_t>(0, value_or(object, "schedule_handled_until", std::int64_t{0}));
	return state;
}

Result<void> save_playout_state(const std::filesystem::path &file, const PlayoutState &state)
{
	return detail::write_file_atomically(file, serialize_playout_state(state));
}

Result<PlayoutState> load_playout_state(const std::filesystem::path &file)
{
	auto text = detail::read_text_file(file);
	if (!text)
		return text.error();
	return deserialize_playout_state(text.value());
}

} // namespace playoutforge::core
