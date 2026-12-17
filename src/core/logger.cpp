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

#include <playoutforge/core/logger.hpp>

namespace playoutforge::core {

std::string_view to_string(LogLevel level) noexcept
{
	switch (level) {
	case LogLevel::debug:
		return "debug";
	case LogLevel::info:
		return "info";
	case LogLevel::warning:
		return "warning";
	case LogLevel::error:
		return "error";
	}
	return "unknown";
}

Logger::Logger(std::shared_ptr<LogSink> sink, LogLevel minimum_level) noexcept
	: sink_(std::move(sink)),
	  minimum_level_(minimum_level)
{
}

void Logger::set_minimum_level(LogLevel level) noexcept
{
	minimum_level_.store(level, std::memory_order_relaxed);
}

LogLevel Logger::minimum_level() const noexcept
{
	return minimum_level_.load(std::memory_order_relaxed);
}

bool Logger::is_enabled(LogLevel level) const noexcept
{
	return sink_ != nullptr && level >= minimum_level();
}

void Logger::log(LogLevel level, std::string_view component, std::string_view message) const noexcept
{
	if (!is_enabled(level))
		return;

	sink_->write(level, component, message);
}

} // namespace playoutforge::core
