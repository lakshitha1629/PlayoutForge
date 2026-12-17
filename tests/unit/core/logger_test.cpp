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

#include <gtest/gtest.h>

#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace playoutforge::core {
namespace {

struct Record {
	LogLevel level;
	std::string component;
	std::string message;
};

class RecordingSink final : public LogSink {
public:
	void write(LogLevel level, std::string_view component, std::string_view message) noexcept override
	{
		std::scoped_lock lock(mutex_);
		records_.push_back({level, std::string(component), std::string(message)});
	}

	std::vector<Record> records() const
	{
		std::scoped_lock lock(mutex_);
		return records_;
	}

private:
	mutable std::mutex mutex_;
	std::vector<Record> records_;
};

class LoggerTest : public ::testing::Test {
protected:
	std::shared_ptr<RecordingSink> sink = std::make_shared<RecordingSink>();
};

TEST_F(LoggerTest, WritesLevelComponentAndMessageToSink)
{
	Logger logger(sink, LogLevel::debug);

	logger.log(LogLevel::warning, "media", "file missing");

	const auto records = sink->records();
	ASSERT_EQ(records.size(), 1u);
	EXPECT_EQ(records[0].level, LogLevel::warning);
	EXPECT_EQ(records[0].component, "media");
	EXPECT_EQ(records[0].message, "file missing");
}

TEST_F(LoggerTest, DefaultMinimumLevelIsInfo)
{
	Logger logger(sink);

	EXPECT_EQ(logger.minimum_level(), LogLevel::info);
	EXPECT_FALSE(logger.is_enabled(LogLevel::debug));
	EXPECT_TRUE(logger.is_enabled(LogLevel::info));
}

TEST_F(LoggerTest, DropsRecordsBelowMinimumLevel)
{
	Logger logger(sink, LogLevel::warning);

	logger.log(LogLevel::debug, "core", "debug");
	logger.log(LogLevel::info, "core", "info");
	logger.log(LogLevel::warning, "core", "warning");
	logger.log(LogLevel::error, "core", "error");

	const auto records = sink->records();
	ASSERT_EQ(records.size(), 2u);
	EXPECT_EQ(records[0].message, "warning");
	EXPECT_EQ(records[1].message, "error");
}

TEST_F(LoggerTest, MinimumLevelCanBeChangedAtRuntime)
{
	Logger logger(sink, LogLevel::error);
	logger.log(LogLevel::info, "core", "dropped");

	logger.set_minimum_level(LogLevel::debug);
	logger.log(LogLevel::debug, "core", "kept");

	const auto records = sink->records();
	ASSERT_EQ(records.size(), 1u);
	EXPECT_EQ(records[0].message, "kept");
}

TEST_F(LoggerTest, FormatsArguments)
{
	Logger logger(sink);

	logger.logf(LogLevel::info, "playlist", "loaded {} items from '{}'", 3, "evening");

	const auto records = sink->records();
	ASSERT_EQ(records.size(), 1u);
	EXPECT_EQ(records[0].message, "loaded 3 items from 'evening'");
}

TEST_F(LoggerTest, PassesPercentAndBraceCharactersThroughUnchanged)
{
	Logger logger(sink);

	logger.log(LogLevel::info, "media", "100% done {not a placeholder}");
	logger.logf(LogLevel::info, "media", "file: {}", "clip_%s_%d{}.mp4");

	const auto records = sink->records();
	ASSERT_EQ(records.size(), 2u);
	EXPECT_EQ(records[0].message, "100% done {not a placeholder}");
	EXPECT_EQ(records[1].message, "file: clip_%s_%d{}.mp4");
}

TEST_F(LoggerTest, HandlesEmptyComponentAndMessage)
{
	Logger logger(sink);

	logger.log(LogLevel::info, "", "");

	const auto records = sink->records();
	ASSERT_EQ(records.size(), 1u);
	EXPECT_TRUE(records[0].component.empty());
	EXPECT_TRUE(records[0].message.empty());
}

TEST(LoggerWithoutSinkTest, NullSinkDiscardsRecordsSafely)
{
	Logger logger(nullptr, LogLevel::debug);

	EXPECT_FALSE(logger.is_enabled(LogLevel::error));
	logger.log(LogLevel::error, "core", "ignored");
	logger.logf(LogLevel::error, "core", "ignored {}", 1);
}

TEST_F(LoggerTest, ConcurrentLoggingDeliversEveryRecord)
{
	Logger logger(sink, LogLevel::debug);
	constexpr int thread_count = 8;
	constexpr int records_per_thread = 500;

	std::vector<std::thread> threads;
	for (int t = 0; t < thread_count; ++t) {
		threads.emplace_back([&logger, t] {
			for (int i = 0; i < records_per_thread; ++i)
				logger.logf(LogLevel::info, "worker", "thread {} record {}", t, i);
		});
	}
	for (auto &thread : threads)
		thread.join();

	EXPECT_EQ(sink->records().size(), static_cast<size_t>(thread_count * records_per_thread));
}

TEST(LogLevelTest, ConvertsToStableNames)
{
	EXPECT_EQ(to_string(LogLevel::debug), "debug");
	EXPECT_EQ(to_string(LogLevel::info), "info");
	EXPECT_EQ(to_string(LogLevel::warning), "warning");
	EXPECT_EQ(to_string(LogLevel::error), "error");
}

} // namespace
} // namespace playoutforge::core
