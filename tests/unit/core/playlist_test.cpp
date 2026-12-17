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

#include <playoutforge/core/playlist.hpp>

#include <gtest/gtest.h>

#include <set>

namespace playoutforge::core {
namespace {

MediaItem item(const std::string &id)
{
	return MediaItem{id, "C:/media/" + id + ".mp4", id};
}

std::vector<std::string> ids(const Playlist &playlist)
{
	std::vector<std::string> result;
	for (const auto &entry : playlist.items())
		result.push_back(entry.id);
	return result;
}

TEST(PlaylistTest, NewPlaylistIsEmptyWithDefaults)
{
	const Playlist playlist("Evening");

	EXPECT_EQ(playlist.name(), "Evening");
	EXPECT_FALSE(playlist.id().empty());
	EXPECT_TRUE(playlist.empty());
	EXPECT_EQ(playlist.repeat_mode(), RepeatMode::off);
	EXPECT_FALSE(playlist.shuffle());
}

TEST(PlaylistTest, AddAppendsInOrder)
{
	Playlist playlist;
	ASSERT_TRUE(playlist.add(item("a")));
	ASSERT_TRUE(playlist.add(item("b")));

	EXPECT_EQ(ids(playlist), (std::vector<std::string>{"a", "b"}));
}

TEST(PlaylistTest, RejectsInvalidItems)
{
	Playlist playlist;
	ASSERT_TRUE(playlist.add(item("a")));

	EXPECT_EQ(playlist.add(MediaItem{"", "x.mp4", "x"}).error().code, ErrorCode::invalid_argument);
	EXPECT_EQ(playlist.add(MediaItem{"b", "", "x"}).error().code, ErrorCode::invalid_argument);
	EXPECT_EQ(playlist.add(item("a")).error().code, ErrorCode::invalid_argument);
	EXPECT_EQ(playlist.size(), 1u);
}

TEST(PlaylistTest, InsertAtBoundaries)
{
	Playlist playlist;
	ASSERT_TRUE(playlist.insert(0, item("b")));
	ASSERT_TRUE(playlist.insert(0, item("a")));
	ASSERT_TRUE(playlist.insert(2, item("c")));

	EXPECT_EQ(ids(playlist), (std::vector<std::string>{"a", "b", "c"}));
	EXPECT_FALSE(playlist.insert(5, item("d")));
}

TEST(PlaylistTest, RemoveValidatesIndex)
{
	Playlist playlist;
	ASSERT_TRUE(playlist.add(item("a")));
	ASSERT_TRUE(playlist.add(item("b")));

	EXPECT_FALSE(playlist.remove(2));
	ASSERT_TRUE(playlist.remove(0));
	EXPECT_EQ(ids(playlist), (std::vector<std::string>{"b"}));
}

TEST(PlaylistTest, MoveReordersItems)
{
	Playlist playlist;
	for (const char *id : {"a", "b", "c", "d"})
		ASSERT_TRUE(playlist.add(item(id)));

	ASSERT_TRUE(playlist.move(0, 3));
	EXPECT_EQ(ids(playlist), (std::vector<std::string>{"b", "c", "d", "a"}));
	ASSERT_TRUE(playlist.move(3, 1));
	EXPECT_EQ(ids(playlist), (std::vector<std::string>{"b", "a", "c", "d"}));
	ASSERT_TRUE(playlist.move(2, 2));
	EXPECT_EQ(ids(playlist), (std::vector<std::string>{"b", "a", "c", "d"}));
	EXPECT_FALSE(playlist.move(0, 4));
	EXPECT_FALSE(playlist.move(4, 0));
}

TEST(PlaylistTest, IndexOfFindsItems)
{
	Playlist playlist;
	ASSERT_TRUE(playlist.add(item("a")));
	ASSERT_TRUE(playlist.add(item("b")));

	EXPECT_EQ(playlist.index_of("b"), 1u);
	EXPECT_FALSE(playlist.index_of("missing").has_value());
}

TEST(PlaylistTest, ClearRemovesEverything)
{
	Playlist playlist;
	ASSERT_TRUE(playlist.add(item("a")));
	playlist.clear();
	EXPECT_TRUE(playlist.empty());
}

TEST(MediaItemTest, MakeMediaItemUsesFileStemAsTitle)
{
	auto created = make_media_item("C:/media/Evening News.mp4");

	ASSERT_TRUE(created);
	EXPECT_EQ(created.value().title, "Evening News");
	EXPECT_EQ(created.value().path, "C:/media/Evening News.mp4");
	EXPECT_FALSE(created.value().id.empty());
}

TEST(MediaItemTest, MakeMediaItemHandlesUnicodeNames)
{
	auto created = make_media_item("C:/media/\xE0\xB6\xB4\xE0\xB7\x94\xE0\xB7\x80\xE0\xB6\xAD\xE0\xB7\x8A.mp4");

	ASSERT_TRUE(created);
	EXPECT_EQ(created.value().title, "\xE0\xB6\xB4\xE0\xB7\x94\xE0\xB7\x80\xE0\xB6\xAD\xE0\xB7\x8A");
}

TEST(MediaItemTest, MakeMediaItemRejectsEmptyPath)
{
	EXPECT_EQ(make_media_item("").error().code, ErrorCode::invalid_argument);
}

TEST(MediaItemTest, GeneratedIdsAreUnique)
{
	std::set<std::string> seen;
	for (int i = 0; i < 1000; ++i)
		EXPECT_TRUE(seen.insert(generate_id()).second);
}

TEST(RepeatModeTest, RoundTripsThroughStrings)
{
	for (RepeatMode mode : {RepeatMode::off, RepeatMode::all, RepeatMode::one})
		EXPECT_EQ(repeat_mode_from_string(to_string(mode)), mode);
	EXPECT_FALSE(repeat_mode_from_string("sometimes").has_value());
}

TEST(PlaylistTest, UpdateReplacesTheItemInPlace)
{
	Playlist playlist("Test");
	ASSERT_TRUE(playlist.add(MediaItem{"a", "C:/media/a.mp4", "a"}));
	ASSERT_TRUE(playlist.add(MediaItem{"b", "C:/media/b.mp4", "b"}));

	MediaItem changed = playlist.items()[0];
	changed.mark_in_ms = 1'500;
	changed.mark_out_ms = 4'000;
	ASSERT_TRUE(playlist.update(changed));
	EXPECT_EQ(playlist.items()[0], changed);
	EXPECT_EQ(playlist.items()[1].id, "b");

	EXPECT_EQ(playlist.update(MediaItem{"missing", "x.mp4", "x"}).error().code, ErrorCode::not_found);
	EXPECT_EQ(playlist.update(MediaItem{"a", "", "x"}).error().code, ErrorCode::invalid_argument);
}

TEST(PlaylistTest, ItemFromAssetKeepsTitleAndTiming)
{
	auto asset = make_media_asset("C:/media/clip.mp4");
	ASSERT_TRUE(asset);
	asset.value().title = "Opening";
	asset.value().metadata.duration_ms = 10'000;
	ASSERT_TRUE(set_marks(asset.value(), 2'000, 5'000));

	const auto item = make_media_item(asset.value());
	ASSERT_TRUE(item);
	EXPECT_NE(item.value().id, asset.value().id);
	EXPECT_EQ(item.value().path, asset.value().path);
	EXPECT_EQ(item.value().title, "Opening");
	EXPECT_EQ(item.value().mark_in_ms, 2'000);
	EXPECT_EQ(item.value().mark_out_ms, 5'000);
}

TEST(PlaylistTest, ComparesWhatIsPlayedAndNotHowItIsCalled)
{
	MediaItem a;
	a.id = "a";
	a.path = "C:/media/clip.mp4";
	a.mark_in_ms = 1'000;
	MediaItem b = a;
	b.id = "b";
	b.title = "Other title";
	EXPECT_TRUE(plays_same_media(a, b));

	b.mark_out_ms = 5'000;
	EXPECT_FALSE(plays_same_media(a, b));
	b = a;
	b.image_duration_ms += 1;
	EXPECT_FALSE(plays_same_media(a, b));
	b = a;
	b.path = "C:/media/other.mp4";
	EXPECT_FALSE(plays_same_media(a, b));
}

} // namespace
} // namespace playoutforge::core
