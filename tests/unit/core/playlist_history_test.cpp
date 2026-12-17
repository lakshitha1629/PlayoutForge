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

#include <playoutforge/core/playlist_history.hpp>

#include <gtest/gtest.h>

namespace playoutforge::core {
namespace {

MediaItem item(const std::string &id)
{
	return MediaItem{id, "C:/media/" + id + ".mp4", id};
}

TEST(PlaylistHistoryTest, UndoAndRedoWalkThroughEdits)
{
	PlaylistHistory history;
	Playlist playlist("Show");
	const Playlist empty = playlist;
	history.record(playlist, "Add a");
	ASSERT_TRUE(playlist.add(item("a")));
	const Playlist one = playlist;
	history.record(playlist, "Add b");
	ASSERT_TRUE(playlist.add(item("b")));
	const Playlist two = playlist;

	EXPECT_EQ(history.undo_label(), "Add b");
	EXPECT_EQ(history.undo(two), one);
	EXPECT_EQ(history.redo_label(), "Add b");
	EXPECT_EQ(history.undo_label(), "Add a");
	EXPECT_EQ(history.undo(one), empty);
	EXPECT_FALSE(history.can_undo());
	EXPECT_FALSE(history.undo(empty).has_value());

	EXPECT_EQ(history.redo(empty), one);
	EXPECT_EQ(history.redo(one), two);
	EXPECT_FALSE(history.can_redo());
}

TEST(PlaylistHistoryTest, NewEditDropsRedo)
{
	PlaylistHistory history;
	Playlist playlist("Show");
	history.record(playlist, "First");
	ASSERT_TRUE(playlist.add(item("a")));
	ASSERT_TRUE(history.undo(playlist).has_value());
	ASSERT_TRUE(history.can_redo());

	history.record(Playlist("Show"), "Second");
	EXPECT_FALSE(history.can_redo());
	EXPECT_EQ(history.redo_label(), "");
	EXPECT_EQ(history.undo_label(), "Second");
}

TEST(PlaylistHistoryTest, KeepsCurrentRepeatAndShuffle)
{
	PlaylistHistory history;
	Playlist playlist("Show");
	history.record(playlist, "Add");
	ASSERT_TRUE(playlist.add(item("a")));
	playlist.set_repeat_mode(RepeatMode::all);
	playlist.set_shuffle(true);

	const auto restored = history.undo(playlist);
	ASSERT_TRUE(restored.has_value());
	EXPECT_TRUE(restored->empty());
	EXPECT_EQ(restored->repeat_mode(), RepeatMode::all);
	EXPECT_TRUE(restored->shuffle());
}

TEST(PlaylistHistoryTest, DropsOldestEntriesBeyondTheLimit)
{
	PlaylistHistory history(2);
	const Playlist playlist("Show");
	history.record(playlist, "1");
	history.record(playlist, "2");
	history.record(playlist, "3");
	ASSERT_TRUE(history.undo(playlist).has_value());
	EXPECT_EQ(history.undo_label(), "2");
	ASSERT_TRUE(history.undo(playlist).has_value());
	EXPECT_FALSE(history.can_undo());
}

} // namespace
} // namespace playoutforge::core
