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

#include "obs-actions.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>

namespace playoutforge::obs_actions {

std::vector<std::string> scene_names()
{
	std::vector<std::string> names;
	char **list = obs_frontend_get_scene_names();
	if (!list)
		return names;
	for (char **name = list; *name; ++name)
		names.emplace_back(*name);
	bfree(list);
	return names;
}

core::Result<void> switch_scene(std::string_view name)
{
	const std::string scene_name(name);
	obs_source_t *source = obs_get_source_by_name(scene_name.c_str());
	if (!source)
		return core::make_error(core::ErrorCode::not_found, "scene '" + scene_name + "' does not exist");

	if (!obs_source_is_scene(source)) {
		obs_source_release(source);
		return core::make_error(core::ErrorCode::invalid_argument, "'" + scene_name + "' is not a scene");
	}

	obs_frontend_set_current_scene(source);
	obs_source_release(source);
	return {};
}

bool streaming_active()
{
	return obs_frontend_streaming_active();
}

void start_streaming()
{
	if (!obs_frontend_streaming_active())
		obs_frontend_streaming_start();
}

void stop_streaming()
{
	if (obs_frontend_streaming_active())
		obs_frontend_streaming_stop();
}

std::string describe_output_code(int code)
{
	switch (code) {
	case OBS_OUTPUT_SUCCESS:
		return "stopped normally";
	case OBS_OUTPUT_BAD_PATH:
		return "invalid server or path";
	case OBS_OUTPUT_CONNECT_FAILED:
		return "could not connect to the server";
	case OBS_OUTPUT_INVALID_STREAM:
		return "the server rejected the stream (check the stream key)";
	case OBS_OUTPUT_ERROR:
		return "output error";
	case OBS_OUTPUT_DISCONNECTED:
		return "disconnected from the server";
	case OBS_OUTPUT_UNSUPPORTED:
		return "unsupported settings";
	case OBS_OUTPUT_NO_SPACE:
		return "no disk space left";
	case OBS_OUTPUT_ENCODE_ERROR:
		return "encoder error";
	default:
		return "error code " + std::to_string(code);
	}
}

} // namespace playoutforge::obs_actions
