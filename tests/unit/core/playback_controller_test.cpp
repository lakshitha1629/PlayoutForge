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

#include <playoutforge/core/playback_controller.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace playoutforge::core {
namespace {

class FakePlayer final : public MediaPlayer {
public:
	Result<void> play(const MediaItem &item) override
	{
		attempts.push_back(item.id);
		if (failing.contains(item.id))
			return make_error(ErrorCode::not_found, "missing file: " + item.path);
		played.push_back(item.id);
		return {};
	}
	void pause() override { ++pause_calls; }
	void resume() override { ++resume_calls; }
	void stop() override { ++stop_calls; }

	std::vector<std::string> attempts;
	std::vector<std::string> played;
	std::set<std::string> failing;
	int pause_calls = 0;
	int resume_calls = 0;
	int stop_calls = 0;
};

Playlist make_playlist(std::initializer_list<const char *> ids, RepeatMode repeat = RepeatMode::off,
		       bool shuffle = false)
{
	Playlist playlist("Test");
	playlist.set_repeat_mode(repeat);
	playlist.set_shuffle(shuffle);
	for (const char *id : ids)
		EXPECT_TRUE(playlist.add(MediaItem{id, std::string("C:/media/") + id + ".mp4", id}));
	return playlist;
}

class PlaybackControllerTest : public ::testing::Test {
protected:
	FakePlayer player;
	PlaybackController controller{player, 1234};
};

TEST_F(PlaybackControllerTest, StartsStoppedWithNothingOnAir)
{
	EXPECT_EQ(controller.state(), PlaybackState::stopped);
	EXPECT_EQ(controller.current_item(), nullptr);
	EXPECT_FALSE(controller.current_index().has_value());
}

TEST_F(PlaybackControllerTest, PlayOnEmptyPlaylistFails)
{
	auto result = controller.play();
	ASSERT_FALSE(result);
	EXPECT_EQ(result.error().code, ErrorCode::invalid_argument);
	EXPECT_EQ(controller.state(), PlaybackState::stopped);
}

TEST_F(PlaybackControllerTest, PlaysSequentiallyAndStopsAtEnd)
{
	controller.set_playlist(make_playlist({"a", "b", "c"}));

	ASSERT_TRUE(controller.play());
	ASSERT_TRUE(controller.on_media_ended());
	ASSERT_TRUE(controller.on_media_ended());
	ASSERT_TRUE(controller.on_media_ended());

	EXPECT_EQ(player.played, (std::vector<std::string>{"a", "b", "c"}));
	EXPECT_EQ(controller.state(), PlaybackState::stopped);
	EXPECT_EQ(player.stop_calls, 1);

	// After finishing the playlist, the next play starts from the top.
	EXPECT_EQ(controller.upcoming_index(), 0u);
	ASSERT_TRUE(controller.play());
	EXPECT_EQ(player.played.back(), "a");
}

TEST_F(PlaybackControllerTest, RepeatAllWrapsAround)
{
	controller.set_playlist(make_playlist({"a", "b"}, RepeatMode::all));

	ASSERT_TRUE(controller.play());
	for (int i = 0; i < 3; ++i)
		ASSERT_TRUE(controller.on_media_ended());

	EXPECT_EQ(player.played, (std::vector<std::string>{"a", "b", "a", "b"}));
	EXPECT_EQ(controller.state(), PlaybackState::playing);
}

TEST_F(PlaybackControllerTest, RepeatOneReplaysCurrentItem)
{
	controller.set_playlist(make_playlist({"a", "b"}, RepeatMode::one));

	ASSERT_TRUE(controller.play());
	ASSERT_TRUE(controller.on_media_ended());
	ASSERT_TRUE(controller.on_media_ended());

	EXPECT_EQ(player.played, (std::vector<std::string>{"a", "a", "a"}));
}

TEST_F(PlaybackControllerTest, ManualNextAndPreviousSkipEvenWithRepeatOne)
{
	controller.set_playlist(make_playlist({"a", "b", "c"}, RepeatMode::one));

	ASSERT_TRUE(controller.play());
	ASSERT_TRUE(controller.next());
	ASSERT_TRUE(controller.next());
	ASSERT_TRUE(controller.previous());

	EXPECT_EQ(player.played, (std::vector<std::string>{"a", "b", "c", "b"}));
}

TEST_F(PlaybackControllerTest, PreviousAtStartRestartsFirstItem)
{
	controller.set_playlist(make_playlist({"a", "b"}));

	ASSERT_TRUE(controller.play());
	ASSERT_TRUE(controller.previous());

	EXPECT_EQ(player.played, (std::vector<std::string>{"a", "a"}));
}

TEST_F(PlaybackControllerTest, NextAtEndWithoutRepeatStops)
{
	controller.set_playlist(make_playlist({"a"}));

	ASSERT_TRUE(controller.play());
	ASSERT_TRUE(controller.next());

	EXPECT_EQ(controller.state(), PlaybackState::stopped);
}

TEST_F(PlaybackControllerTest, PlayAtStartsChosenItem)
{
	controller.set_playlist(make_playlist({"a", "b", "c"}));

	ASSERT_TRUE(controller.play_at(2));
	EXPECT_EQ(controller.current_index(), 2u);
	EXPECT_EQ(controller.current_item()->id, "c");
	EXPECT_FALSE(controller.play_at(3));
}

TEST_F(PlaybackControllerTest, PauseAndResume)
{
	controller.set_playlist(make_playlist({"a"}));
	ASSERT_TRUE(controller.play());

	controller.pause();
	EXPECT_EQ(controller.state(), PlaybackState::paused);
	EXPECT_EQ(player.pause_calls, 1);

	ASSERT_TRUE(controller.play());
	EXPECT_EQ(controller.state(), PlaybackState::playing);
	EXPECT_EQ(player.resume_calls, 1);
	EXPECT_EQ(player.played.size(), 1u);
}

TEST_F(PlaybackControllerTest, PauseWhenStoppedDoesNothing)
{
	controller.pause();
	EXPECT_EQ(player.pause_calls, 0);
	EXPECT_EQ(controller.state(), PlaybackState::stopped);
}

TEST_F(PlaybackControllerTest, StopThenPlayRestartsCurrentItem)
{
	controller.set_playlist(make_playlist({"a", "b"}));
	ASSERT_TRUE(controller.play());
	ASSERT_TRUE(controller.next());

	controller.stop();
	EXPECT_EQ(controller.state(), PlaybackState::stopped);
	EXPECT_EQ(controller.current_item(), nullptr);
	EXPECT_EQ(controller.upcoming_index(), 1u);

	ASSERT_TRUE(controller.play());
	EXPECT_EQ(player.played, (std::vector<std::string>{"a", "b", "b"}));
}

TEST_F(PlaybackControllerTest, MediaEndedWhileStoppedIsIgnored)
{
	controller.set_playlist(make_playlist({"a", "b"}));
	ASSERT_TRUE(controller.on_media_ended());
	EXPECT_TRUE(player.played.empty());
}

TEST_F(PlaybackControllerTest, SkipsUnplayableItems)
{
	controller.set_playlist(make_playlist({"a", "b", "c"}));
	player.failing = {"b"};

	ASSERT_TRUE(controller.play());
	ASSERT_TRUE(controller.on_media_ended());

	EXPECT_EQ(player.attempts, (std::vector<std::string>{"a", "b", "c"}));
	EXPECT_EQ(controller.current_item()->id, "c");
}

TEST_F(PlaybackControllerTest, StopsWithErrorWhenNothingIsPlayable)
{
	controller.set_playlist(make_playlist({"a", "b"}, RepeatMode::all));
	player.failing = {"a", "b"};

	auto result = controller.play();

	ASSERT_FALSE(result);
	EXPECT_EQ(result.error().code, ErrorCode::not_found);
	EXPECT_EQ(controller.state(), PlaybackState::stopped);
	// Each item is tried exactly once even with repeat enabled: no endless loop.
	EXPECT_EQ(player.attempts.size(), 2u);
}

TEST_F(PlaybackControllerTest, LiveEditKeepsCurrentItemPlaying)
{
	controller.set_playlist(make_playlist({"a", "b", "c"}));
	ASSERT_TRUE(controller.play_at(1));

	controller.set_playlist(make_playlist({"x", "a", "b", "c"}));

	EXPECT_EQ(controller.current_index(), 2u);
	EXPECT_EQ(controller.current_item()->id, "b");
	EXPECT_EQ(player.played.size(), 1u);

	ASSERT_TRUE(controller.on_media_ended());
	EXPECT_EQ(player.played.back(), "c");
}

TEST_F(PlaybackControllerTest, RemovingCurrentItemLetsItFinishThenContinues)
{
	controller.set_playlist(make_playlist({"a", "b", "c"}));
	ASSERT_TRUE(controller.play_at(1));

	controller.set_playlist(make_playlist({"a", "c"}));

	EXPECT_EQ(controller.state(), PlaybackState::playing);
	ASSERT_NE(controller.current_item(), nullptr);
	EXPECT_EQ(controller.current_item()->id, "b");
	EXPECT_FALSE(controller.current_index().has_value());
	EXPECT_EQ(controller.upcoming_index(), 1u);
	EXPECT_EQ(player.stop_calls, 0);

	ASSERT_TRUE(controller.on_media_ended());
	EXPECT_EQ(player.played.back(), "c");
}

TEST_F(PlaybackControllerTest, RemovingCurrentLastItemStopsAtEnd)
{
	controller.set_playlist(make_playlist({"a", "b"}));
	ASSERT_TRUE(controller.play_at(1));

	controller.set_playlist(make_playlist({"a"}));
	ASSERT_TRUE(controller.on_media_ended());

	EXPECT_EQ(controller.state(), PlaybackState::stopped);
}

TEST_F(PlaybackControllerTest, ClearingPlaylistDuringPlaybackDoesNotInterrupt)
{
	controller.set_playlist(make_playlist({"a", "b"}));
	ASSERT_TRUE(controller.play());

	controller.set_playlist(make_playlist({}));
	EXPECT_EQ(controller.state(), PlaybackState::playing);
	EXPECT_EQ(player.stop_calls, 0);

	ASSERT_TRUE(controller.on_media_ended());
	EXPECT_EQ(controller.state(), PlaybackState::stopped);
}

TEST_F(PlaybackControllerTest, ShufflePlaysEveryItemOncePerPass)
{
	controller.set_playlist(make_playlist({"a", "b", "c", "d", "e"}, RepeatMode::off, true));

	ASSERT_TRUE(controller.play());
	while (controller.state() == PlaybackState::playing)
		ASSERT_TRUE(controller.on_media_ended());

	std::vector<std::string> sorted = player.played;
	std::sort(sorted.begin(), sorted.end());
	EXPECT_EQ(sorted, (std::vector<std::string>{"a", "b", "c", "d", "e"}));
}

TEST_F(PlaybackControllerTest, ShuffleIsDeterministicForAGivenSeed)
{
	FakePlayer other_player;
	PlaybackController other(other_player, 1234);
	controller.set_playlist(make_playlist({"a", "b", "c", "d", "e"}, RepeatMode::off, true));
	other.set_playlist(make_playlist({"a", "b", "c", "d", "e"}, RepeatMode::off, true));

	ASSERT_TRUE(controller.play());
	ASSERT_TRUE(other.play());
	for (int i = 0; i < 4; ++i) {
		ASSERT_TRUE(controller.on_media_ended());
		ASSERT_TRUE(other.on_media_ended());
	}
	EXPECT_EQ(player.played, other_player.played);
}

TEST_F(PlaybackControllerTest, ShuffleRepeatAllAvoidsImmediateRepeatAcrossPasses)
{
	controller.set_playlist(make_playlist({"a", "b", "c"}, RepeatMode::all, true));

	ASSERT_TRUE(controller.play());
	for (int i = 0; i < 30; ++i)
		ASSERT_TRUE(controller.on_media_ended());

	for (std::size_t i = 1; i < player.played.size(); ++i)
		EXPECT_NE(player.played[i], player.played[i - 1]) << "at " << i;
}

TEST_F(PlaybackControllerTest, EnablingShuffleKeepsCurrentItem)
{
	controller.set_playlist(make_playlist({"a", "b", "c", "d"}));
	ASSERT_TRUE(controller.play_at(2));

	controller.set_shuffle(true);

	EXPECT_EQ(controller.current_index(), 2u);
	EXPECT_EQ(controller.current_item()->id, "c");
	EXPECT_EQ(player.played.size(), 1u);
}

TEST_F(PlaybackControllerTest, UpcomingIndexFollowsRepeatMode)
{
	controller.set_playlist(make_playlist({"a", "b"}));
	EXPECT_EQ(controller.upcoming_index(), 0u);

	ASSERT_TRUE(controller.play_at(1));
	EXPECT_FALSE(controller.upcoming_index().has_value());

	controller.set_repeat_mode(RepeatMode::all);
	EXPECT_EQ(controller.upcoming_index(), 0u);

	controller.set_repeat_mode(RepeatMode::one);
	EXPECT_EQ(controller.upcoming_index(), 1u);
}

} // namespace
} // namespace playoutforge::core
