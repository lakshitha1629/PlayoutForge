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

#include <gtest/gtest.h>

#include <memory>
#include <string>

namespace playoutforge::core {
namespace {

Result<int> parse_positive(int input)
{
	if (input <= 0)
		return make_error(ErrorCode::invalid_argument, "value must be positive");
	return input;
}

TEST(ResultTest, HoldsValueOnSuccess)
{
	const Result<int> result = parse_positive(42);

	ASSERT_TRUE(result.has_value());
	EXPECT_TRUE(static_cast<bool>(result));
	EXPECT_EQ(result.value(), 42);
}

TEST(ResultTest, HoldsErrorOnFailure)
{
	const Result<int> result = parse_positive(0);

	ASSERT_FALSE(result.has_value());
	EXPECT_FALSE(static_cast<bool>(result));
	EXPECT_EQ(result.error().code, ErrorCode::invalid_argument);
	EXPECT_EQ(result.error().message, "value must be positive");
}

TEST(ResultTest, ValueOrReturnsFallbackOnlyOnError)
{
	EXPECT_EQ(parse_positive(7).value_or(-1), 7);
	EXPECT_EQ(parse_positive(-3).value_or(-1), -1);
}

TEST(ResultTest, SupportsMoveOnlyValues)
{
	Result<std::unique_ptr<int>> result(std::make_unique<int>(5));

	ASSERT_TRUE(result.has_value());
	std::unique_ptr<int> owned = std::move(result).value();
	ASSERT_NE(owned, nullptr);
	EXPECT_EQ(*owned, 5);
}

TEST(ResultTest, ValueCanBeModifiedInPlace)
{
	Result<std::string> result(std::string("evening"));

	result.value() += " news";

	EXPECT_EQ(result.value(), "evening news");
}

TEST(ResultVoidTest, DefaultIsSuccess)
{
	const Result<void> result;

	EXPECT_TRUE(result.has_value());
}

TEST(ResultVoidTest, HoldsError)
{
	const Result<void> result = make_error(ErrorCode::io_error, "disk full");

	ASSERT_FALSE(result.has_value());
	EXPECT_EQ(result.error(), (Error{ErrorCode::io_error, "disk full"}));
}

TEST(ErrorCodeTest, ConvertsToStableNames)
{
	EXPECT_EQ(to_string(ErrorCode::invalid_argument), "invalid_argument");
	EXPECT_EQ(to_string(ErrorCode::not_found), "not_found");
	EXPECT_EQ(to_string(ErrorCode::io_error), "io_error");
	EXPECT_EQ(to_string(ErrorCode::parse_error), "parse_error");
	EXPECT_EQ(to_string(ErrorCode::internal), "internal");
}

} // namespace
} // namespace playoutforge::core
