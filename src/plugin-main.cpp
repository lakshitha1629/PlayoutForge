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

#include <obs-module.h>
#include <plugin-support.h>

#include "obs-log-sink.hpp"
#include "player-source.hpp"
#include "playoutforge-dock.hpp"

#include <playoutforge/core/logger.hpp>

#include <exception>
#include <memory>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

OBS_MODULE_AUTHOR(PLUGIN_AUTHOR)

MODULE_EXPORT const char *obs_module_name(void)
{
	return obs_module_text("PlayoutForge.Name");
}

MODULE_EXPORT const char *obs_module_description(void)
{
	return obs_module_text("PlayoutForge.Description");
}

namespace {

constexpr const char *log_component = "plugin";

// Module-lifetime logger, created in obs_module_load and released in obs_module_unload.
std::unique_ptr<playoutforge::core::Logger> module_logger;

} // namespace

// Exceptions must never cross into libobs, so both entry points catch everything.
bool obs_module_load(void)
{
	try {
		module_logger = std::make_unique<playoutforge::core::Logger>(
			std::make_shared<playoutforge::ObsLogSink>(), playoutforge::core::LogLevel::info);

		playoutforge::player_source::register_type();

		// A dock registration failure is logged but does not prevent OBS from loading the module.
		playoutforge::register_dock(*module_logger);

		module_logger->logf(playoutforge::core::LogLevel::info, log_component,
				    "plugin loaded successfully (version {})", PLUGIN_VERSION);
		return true;
	} catch (const std::exception &e) {
		obs_log(LOG_ERROR, "plugin failed to load: %s", e.what());
	} catch (...) {
		obs_log(LOG_ERROR, "plugin failed to load: unknown error");
	}

	module_logger.reset();
	return false;
}

void obs_module_unload(void)
{
	if (module_logger)
		module_logger->log(playoutforge::core::LogLevel::info, log_component, "plugin unloaded");

	module_logger.reset();
}
