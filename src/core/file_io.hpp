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

// Internal helpers shared by the core persistence code.

#include <playoutforge/core/result.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace playoutforge::core::detail {

// Upper bound for files the core reads, so a corrupted or hostile file cannot
// exhaust memory. Far beyond any realistic playlist, schedule or settings file.
inline constexpr std::uintmax_t max_data_file_size = 64ull * 1024 * 1024;

// Writes `content` to a temporary file and then replaces `file`, so a crash
// mid-write never leaves a truncated file behind. Creates parent directories.
Result<void> write_file_atomically(const std::filesystem::path &file, std::string_view content);

// Reads a whole file. Missing files report ErrorCode::not_found.
Result<std::string> read_text_file(const std::filesystem::path &file);

} // namespace playoutforge::core::detail
