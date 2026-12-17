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

#include <playoutforge/core/logger.hpp>

namespace playoutforge {

// Writes core log records to the OBS Studio log. libobs logging is
// thread-safe, so this sink needs no locking of its own.
class ObsLogSink final : public core::LogSink {
public:
	void write(core::LogLevel level, std::string_view component, std::string_view message) noexcept override;
};

} // namespace playoutforge
