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

#include "obs-log-sink.hpp"

#include <obs-module.h>
#include <plugin-support.h>

#include <climits>

namespace playoutforge {

namespace {

int to_obs_level(core::LogLevel level) noexcept
{
	switch (level) {
	case core::LogLevel::debug:
		return LOG_DEBUG;
	case core::LogLevel::info:
		return LOG_INFO;
	case core::LogLevel::warning:
		return LOG_WARNING;
	case core::LogLevel::error:
		return LOG_ERROR;
	}
	return LOG_INFO;
}

int clamp_length(std::string_view text) noexcept
{
	return text.size() > static_cast<size_t>(INT_MAX) ? INT_MAX : static_cast<int>(text.size());
}

} // namespace

void ObsLogSink::write(core::LogLevel level, std::string_view component, std::string_view message) noexcept
{
	// The message is passed as an argument, never as the format string, so
	// '%' characters in file names or user input cannot corrupt the call.
	blog(to_obs_level(level), "[%s] [%.*s] %.*s", PLUGIN_NAME, clamp_length(component), component.data(),
	     clamp_length(message), message.data());
}

} // namespace playoutforge
