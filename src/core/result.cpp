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

#include <playoutforge/core/result.hpp>

namespace playoutforge::core {

std::string_view to_string(ErrorCode code) noexcept
{
	switch (code) {
	case ErrorCode::invalid_argument:
		return "invalid_argument";
	case ErrorCode::not_found:
		return "not_found";
	case ErrorCode::io_error:
		return "io_error";
	case ErrorCode::parse_error:
		return "parse_error";
	case ErrorCode::internal:
		return "internal";
	}
	return "unknown";
}

} // namespace playoutforge::core
