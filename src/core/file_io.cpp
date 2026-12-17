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

#include "file_io.hpp"

#include <fstream>
#include <iterator>
#include <system_error>

namespace playoutforge::core::detail {

Result<void> write_file_atomically(const std::filesystem::path &file, std::string_view content)
{
	std::error_code ec;
	if (file.has_parent_path()) {
		std::filesystem::create_directories(file.parent_path(), ec);
		if (ec)
			return make_error(ErrorCode::io_error, "cannot create directory: " + ec.message());
	}

	std::filesystem::path temporary = file;
	temporary += ".tmp";

	{
		std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
		if (!out)
			return make_error(ErrorCode::io_error, "cannot open file for writing");
		out.write(content.data(), static_cast<std::streamsize>(content.size()));
		out.flush();
		if (!out)
			return make_error(ErrorCode::io_error, "failed to write file");
	}

	std::filesystem::rename(temporary, file, ec);
	if (ec) {
		std::filesystem::remove(temporary, ec);
		return make_error(ErrorCode::io_error, "cannot replace file");
	}
	return {};
}

Result<std::string> read_text_file(const std::filesystem::path &file)
{
	std::error_code ec;
	if (!std::filesystem::exists(file, ec))
		return make_error(ErrorCode::not_found, "file does not exist");

	const auto size = std::filesystem::file_size(file, ec);
	if (ec)
		return make_error(ErrorCode::io_error, "cannot read file size");
	if (size > max_data_file_size)
		return make_error(ErrorCode::parse_error, "file is too large");

	std::ifstream in(file, std::ios::binary);
	if (!in)
		return make_error(ErrorCode::io_error, "cannot open file");

	return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

} // namespace playoutforge::core::detail
