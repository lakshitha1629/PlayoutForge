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

#include <string>
#include <string_view>
#include <vector>

// Thin wrappers around the OBS frontend API used by schedules and the
// Stream Guardian. Call them from the OBS UI thread only.
namespace playoutforge::obs_actions {

// Names of the scenes in the current scene collection, in OBS order.
std::vector<std::string> scene_names();

// Switches the program output to the named scene.
core::Result<void> switch_scene(std::string_view name);

bool streaming_active();
void start_streaming();
void stop_streaming();

// Human-readable description of an OBS output stop code (OBS_OUTPUT_*).
std::string describe_output_code(int code);

} // namespace playoutforge::obs_actions
