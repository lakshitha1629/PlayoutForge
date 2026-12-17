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

#include <atomic>
#include <format>
#include <memory>
#include <string_view>
#include <utility>

namespace playoutforge::core {

enum class LogLevel { debug, info, warning, error };

std::string_view to_string(LogLevel level) noexcept;

// Destination for log records. Implementations must be thread-safe, because a
// Logger can be shared between threads, and must not throw.
class LogSink {
public:
	virtual ~LogSink() = default;
	virtual void write(LogLevel level, std::string_view component, std::string_view message) noexcept = 0;
};

// Structured logger: every record carries a level and the name of the
// component that produced it. Records below the minimum level are dropped
// before any formatting work is done.
class Logger {
public:
	// A null sink produces a logger that discards every record.
	explicit Logger(std::shared_ptr<LogSink> sink, LogLevel minimum_level = LogLevel::info) noexcept;

	void set_minimum_level(LogLevel level) noexcept;
	[[nodiscard]] LogLevel minimum_level() const noexcept;
	[[nodiscard]] bool is_enabled(LogLevel level) const noexcept;

	void log(LogLevel level, std::string_view component, std::string_view message) const noexcept;

	template<typename... Args>
	void logf(LogLevel level, std::string_view component, std::format_string<Args...> format,
		  Args &&...args) const noexcept
	{
		if (!is_enabled(level))
			return;

		try {
			log(level, component, std::format(format, std::forward<Args>(args)...));
		} catch (...) {
			// std::format only throws on allocation failure here, because the
			// format string is checked at compile time.
			log(level, component, "<log message formatting failed>");
		}
	}

private:
	std::shared_ptr<LogSink> sink_;
	std::atomic<LogLevel> minimum_level_;
};

} // namespace playoutforge::core
