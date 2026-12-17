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

#include <cassert>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace playoutforge::core {

enum class ErrorCode {
	invalid_argument,
	not_found,
	io_error,
	parse_error,
	internal,
};

std::string_view to_string(ErrorCode code) noexcept;

struct Error {
	ErrorCode code;
	std::string message;

	friend bool operator==(const Error &, const Error &) = default;
};

// Value-or-error return type for operations that can fail in expected ways,
// such as invalid user input or unreadable files. Exceptions remain reserved
// for programming errors and are caught at module boundaries.
template<typename T> class [[nodiscard]] Result {
public:
	Result(T value) : storage_(std::in_place_index<0>, std::move(value)) {}
	Result(Error error) : storage_(std::in_place_index<1>, std::move(error)) {}

	[[nodiscard]] bool has_value() const noexcept { return storage_.index() == 0; }
	explicit operator bool() const noexcept { return has_value(); }

	[[nodiscard]] T &value() &
	{
		assert(has_value());
		return std::get<0>(storage_);
	}
	[[nodiscard]] const T &value() const &
	{
		assert(has_value());
		return std::get<0>(storage_);
	}
	[[nodiscard]] T &&value() &&
	{
		assert(has_value());
		return std::get<0>(std::move(storage_));
	}

	[[nodiscard]] const Error &error() const &
	{
		assert(!has_value());
		return std::get<1>(storage_);
	}

	template<typename U> [[nodiscard]] T value_or(U &&fallback) const &
	{
		return has_value() ? std::get<0>(storage_) : static_cast<T>(std::forward<U>(fallback));
	}

private:
	std::variant<T, Error> storage_;
};

template<> class [[nodiscard]] Result<void> {
public:
	Result() = default;
	Result(Error error) : error_(std::move(error)), has_error_(true) {}

	[[nodiscard]] bool has_value() const noexcept { return !has_error_; }
	explicit operator bool() const noexcept { return has_value(); }

	[[nodiscard]] const Error &error() const &
	{
		assert(has_error_);
		return error_;
	}

private:
	Error error_{ErrorCode::internal, {}};
	bool has_error_ = false;
};

inline Error make_error(ErrorCode code, std::string message)
{
	return Error{code, std::move(message)};
}

} // namespace playoutforge::core
