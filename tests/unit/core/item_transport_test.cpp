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

#include <playoutforge/core/item_transport.hpp>

#include <gtest/gtest.h>

namespace playoutforge::core {
namespace {

using Action = ItemTransport::Action;

constexpr std::int64_t duration = 10'000;

// Ticks until something other than `none` is returned.
Action next_action(ItemTransport &transport, ItemTransport::Reading reading, int max_ticks = 1000)
{
	for (int i = 0; i < max_ticks; ++i) {
		const Action action = transport.tick(reading);
		if (action != Action::none)
			return action;
	}
	return Action::none;
}

TEST(ItemTransportTest, UntrimmedItemIsShownOnceOpenAndNeverEndedEarly)
{
	ItemTransport transport;
	transport.start({});
	EXPECT_TRUE(transport.cueing());
	EXPECT_EQ(transport.tick({0, 0}), Action::none);
	EXPECT_EQ(transport.tick({0, duration}), Action::reveal);
	EXPECT_FALSE(transport.cueing());
	EXPECT_EQ(next_action(transport, {duration, duration}), Action::none);
}

TEST(ItemTransportTest, StaysHiddenUntilMarkInIsReached)
{
	ItemTransport transport;
	transport.start({4'000, std::nullopt, std::nullopt});
	ASSERT_EQ(transport.tick({0, duration}), Action::seek);
	EXPECT_EQ(transport.start_ms(), 4'000);

	// The seek landed on the keyframe at 2 s and the media plays on from there.
	int seeks = 0;
	for (std::int64_t position = 2'000; position < 4'000; position += ItemTransport::tick_interval_ms) {
		const Action action = transport.tick({position, duration});
		ASSERT_TRUE(action == Action::none || action == Action::seek) << position;
		seeks += action == Action::seek ? 1 : 0;
		ASSERT_TRUE(transport.cueing());
	}
	EXPECT_LE(seeks, 2); // repeated only in case the first one was lost
	EXPECT_EQ(transport.tick({4'000, duration}), Action::reveal);
}

TEST(ItemTransportTest, WaitsForADistantKeyframe)
{
	constexpr std::int64_t long_duration = 60'000;
	ItemTransport transport;
	transport.start({25'000, std::nullopt, std::nullopt});
	ASSERT_EQ(transport.tick({0, long_duration}), Action::seek);
	for (std::int64_t position = 5'000; position < 25'000; position += ItemTransport::tick_interval_ms)
		ASSERT_NE(transport.tick({position, long_duration}), Action::reveal) << position;
	EXPECT_EQ(transport.tick({25'000, long_duration}), Action::reveal);
}

TEST(ItemTransportTest, FinishesAtMarkOutOnce)
{
	ItemTransport transport;
	transport.start({0, 3'000, std::nullopt});
	ASSERT_EQ(transport.tick({0, duration}), Action::reveal);
	EXPECT_EQ(transport.tick({2'999, duration}), Action::none);
	EXPECT_EQ(transport.tick({3'000, duration}), Action::finish);
	EXPECT_EQ(transport.tick({3'020, duration}), Action::none);
}

TEST(ItemTransportTest, IgnoresStalePositionAfterReplayingTheSameFile)
{
	ItemTransport transport;
	transport.start({0, 3'000, std::nullopt});
	EXPECT_EQ(transport.tick({3'010, duration}), Action::none);
	EXPECT_EQ(transport.tick({40, duration}), Action::reveal);
	EXPECT_EQ(transport.tick({60, duration}), Action::none);
}

TEST(ItemTransportTest, ResumesInsideTheMarksOnly)
{
	ItemTransport transport;
	transport.start({2'000, 8'000, 5'000});
	EXPECT_EQ(transport.start_ms(), 5'000);
	transport.start({2'000, 8'000, 1'000});
	EXPECT_EQ(transport.start_ms(), 2'000);
	transport.start({2'000, 8'000, 9'000});
	EXPECT_EQ(transport.start_ms(), 2'000);
}

TEST(ItemTransportTest, FallsBackWhenTheFileIsShorterThanTheMarks)
{
	ItemTransport transport;
	transport.start({2'000, std::nullopt, 20'000});
	ASSERT_EQ(transport.tick({0, duration}), Action::seek);
	EXPECT_EQ(transport.start_ms(), 2'000);

	transport.start({30'000, std::nullopt, std::nullopt});
	EXPECT_EQ(transport.tick({0, duration}), Action::reveal);
}

TEST(ItemTransportTest, FailsWhenTheMediaNeverOpens)
{
	ItemTransport transport;
	transport.start({});
	EXPECT_EQ(next_action(transport, {0, 0}), Action::fail);
	EXPECT_EQ(transport.tick({0, 0}), Action::none);
}

TEST(ItemTransportTest, ShowsMediaThatCannotBePositioned)
{
	ItemTransport transport;
	transport.start({4'000, std::nullopt, std::nullopt});
	ASSERT_EQ(transport.tick({0, duration}), Action::seek);
	Action action = Action::none;
	for (int i = 0; i < 1000 && action != Action::reveal; ++i)
		action = transport.tick({0, duration});
	EXPECT_EQ(action, Action::reveal);
}

TEST(ItemTransportTest, StopEndsTheItemSilently)
{
	ItemTransport transport;
	transport.start({0, 1'000, std::nullopt});
	transport.stop();
	EXPECT_FALSE(transport.cueing());
	EXPECT_EQ(next_action(transport, {5'000, duration}), Action::none);
}

} // namespace
} // namespace playoutforge::core
