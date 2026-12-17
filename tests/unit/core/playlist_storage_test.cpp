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

#include <playoutforge/core/playlist_storage.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

namespace playoutforge::core {
namespace {

Playlist sample_playlist()
{
	Playlist playlist("Morning \"Show\"");
	playlist.set_repeat_mode(RepeatMode::all);
	playlist.set_shuffle(true);
	EXPECT_TRUE(playlist.add(MediaItem{"a1", "C:/media/intro.mp4", "Intro"}));
	EXPECT_TRUE(playlist.add(MediaItem{"b2", "D:/clips/\xE0\xB6\xB4\xE0\xB7\x94.mov", "Unicode \xE2\x9C\x93"}));
	return playlist;
}

class TempDirectory {
public:
	TempDirectory() : path_(std::filesystem::temp_directory_path() / ("playoutforge-test-" + generate_id()))
	{
		std::filesystem::create_directories(path_);
	}
	~TempDirectory()
	{
		std::error_code ec;
		std::filesystem::remove_all(path_, ec);
	}
	const std::filesystem::path &path() const { return path_; }

private:
	std::filesystem::path path_;
};

TEST(PlaylistStorageTest, SerializeDeserializeRoundTrip)
{
	const Playlist original = sample_playlist();

	auto restored = deserialize_playlist(serialize_playlist(original));

	ASSERT_TRUE(restored) << restored.error().message;
	EXPECT_EQ(restored.value(), original);
}

TEST(PlaylistStorageTest, EmptyPlaylistRoundTrips)
{
	const Playlist original("Empty");
	auto restored = deserialize_playlist(serialize_playlist(original));
	ASSERT_TRUE(restored);
	EXPECT_EQ(restored.value(), original);
}

TEST(PlaylistStorageTest, RejectsMalformedDocuments)
{
	const char *invalid_documents[] = {
		"",
		"not json",
		"[]",
		R"({"playlist":{}})",
		R"({"version":99,"playlist":{"id":"x","name":"n","repeat":"off","shuffle":false,"items":[]}})",
		R"({"version":1})",
		R"({"version":1,"playlist":{"id":"x","name":"n","repeat":"maybe","shuffle":false,"items":[]}})",
		R"({"version":1,"playlist":{"id":"x","name":"n","repeat":"off","shuffle":"no","items":[]}})",
		R"({"version":1,"playlist":{"id":"x","name":"n","repeat":"off","shuffle":false,"items":{}}})",
		R"({"version":1,"playlist":{"id":"x","name":"n","repeat":"off","shuffle":false,"items":[1]}})",
		R"({"version":1,"playlist":{"id":"x","name":"n","repeat":"off","shuffle":false,"items":[{"id":"a","title":"t"}]}})",
		R"({"version":1,"playlist":{"id":"x","name":"n","repeat":"off","shuffle":false,"items":[{"id":"a","path":"p","title":"t"},{"id":"a","path":"q","title":"u"}]}})",
	};

	for (const char *document : invalid_documents) {
		auto result = deserialize_playlist(document);
		EXPECT_FALSE(result) << document;
		if (!result)
			EXPECT_EQ(result.error().code, ErrorCode::parse_error) << document;
	}
}

TEST(PlaylistStorageTest, SaveAndLoadFile)
{
	TempDirectory dir;
	const auto file = dir.path() / "nested" / "playlist.json";
	const Playlist original = sample_playlist();

	ASSERT_TRUE(save_playlist(file, original));
	EXPECT_FALSE(std::filesystem::exists(file.string() + ".tmp"));

	auto loaded = load_playlist(file);
	ASSERT_TRUE(loaded) << loaded.error().message;
	EXPECT_EQ(loaded.value(), original);
}

TEST(PlaylistStorageTest, SaveReplacesExistingFile)
{
	TempDirectory dir;
	const auto file = dir.path() / "playlist.json";

	const Playlist second = sample_playlist();
	ASSERT_TRUE(save_playlist(file, Playlist("First")));
	ASSERT_TRUE(save_playlist(file, second));

	auto loaded = load_playlist(file);
	ASSERT_TRUE(loaded);
	EXPECT_EQ(loaded.value(), second);
}

TEST(PlaylistStorageTest, LoadMissingFileReportsNotFound)
{
	TempDirectory dir;
	auto loaded = load_playlist(dir.path() / "missing.json");
	ASSERT_FALSE(loaded);
	EXPECT_EQ(loaded.error().code, ErrorCode::not_found);
}

TEST(PlaylistStorageTest, LoadCorruptedFileReportsParseError)
{
	TempDirectory dir;
	const auto file = dir.path() / "playlist.json";
	std::ofstream(file) << "{\"version\":1,\"playlist\":{";

	auto loaded = load_playlist(file);
	ASSERT_FALSE(loaded);
	EXPECT_EQ(loaded.error().code, ErrorCode::parse_error);
}

TEST(M3uTest, ExportWritesExtendedM3u)
{
	Playlist playlist;
	ASSERT_TRUE(playlist.add(MediaItem{"a", "C:/media/intro.mp4", "Intro"}));

	EXPECT_EQ(export_m3u(playlist), "#EXTM3U\n#EXTINF:-1,Intro\nC:/media/intro.mp4\n");
}

TEST(M3uTest, ImportReadsTitlesPathsAndSkipsComments)
{
	const std::string text = "\xEF\xBB\xBF#EXTM3U\r\n"
				 "#EXTINF:120,Opening Titles\r\n"
				 "C:/media/opening.mp4\r\n"
				 "\r\n"
				 "# a comment\n"
				 "D:/clips/news.mov\n";

	auto playlist = import_m3u(text, "Imported");

	ASSERT_TRUE(playlist) << playlist.error().message;
	ASSERT_EQ(playlist.value().size(), 2u);
	EXPECT_EQ(playlist.value().name(), "Imported");
	EXPECT_EQ(playlist.value().items()[0].title, "Opening Titles");
	EXPECT_EQ(playlist.value().items()[0].path, "C:/media/opening.mp4");
	EXPECT_EQ(playlist.value().items()[1].title, "news");
}

TEST(M3uTest, ImportResolvesRelativePathsAgainstBaseDirectory)
{
	auto playlist = import_m3u("clips/one.mp4\n", "Relative", std::filesystem::path("C:/shows"));

	ASSERT_TRUE(playlist);
	EXPECT_EQ(std::filesystem::path(playlist.value().items()[0].path),
		  std::filesystem::path("C:/shows/clips/one.mp4"));
}

TEST(M3uTest, ImportKeepsUrlsUnchanged)
{
	auto playlist = import_m3u("https://example.com/stream.m3u8\n", "Urls", std::filesystem::path("C:/shows"));

	ASSERT_TRUE(playlist);
	EXPECT_EQ(playlist.value().items()[0].path, "https://example.com/stream.m3u8");
}

TEST(M3uTest, ExportThenImportPreservesEntries)
{
	const Playlist original = sample_playlist();
	auto imported = import_m3u(export_m3u(original), "Copy");

	ASSERT_TRUE(imported);
	ASSERT_EQ(imported.value().size(), original.size());
	for (std::size_t i = 0; i < original.size(); ++i) {
		EXPECT_EQ(imported.value().items()[i].title, original.items()[i].title);
		EXPECT_EQ(imported.value().items()[i].path, original.items()[i].path);
	}
}

TEST(PlaylistStorageTest, KeepsMarksAndImageDuration)
{
	Playlist original("Trimmed");
	MediaItem clip{"a", "C:/media/clip.mp4", "Clip"};
	clip.mark_in_ms = 1'250;
	clip.mark_out_ms = 9'000;
	MediaItem image{"b", "C:/media/card.png", "Card"};
	image.image_duration_ms = 4'500;
	ASSERT_TRUE(original.add(clip));
	ASSERT_TRUE(original.add(image));

	const auto restored = deserialize_playlist(serialize_playlist(original));
	ASSERT_TRUE(restored) << restored.error().message;
	EXPECT_EQ(restored.value(), original);
}

TEST(PlaylistStorageTest, ReadsItemsWithoutOrWithUnusableTiming)
{
	const auto restored = deserialize_playlist(R"({"version":1,"playlist":{"id":"p","name":"n","repeat":"off",
		"shuffle":false,"items":[
		{"id":"a","path":"a.mp4","title":"a"},
		{"id":"b","path":"b.mp4","title":"b","mark_in_ms":5000,"mark_out_ms":4000},
		{"id":"c","path":"c.mp4","title":"c","mark_in_ms":-5,"mark_out_ms":"x"},
		{"id":"d","path":"d.png","title":"d","image_duration_ms":0}]}})");
	ASSERT_TRUE(restored) << restored.error().message;
	const auto &items = restored.value().items();
	ASSERT_EQ(items.size(), 4u);
	EXPECT_EQ(items[0].mark_in_ms, 0);
	EXPECT_FALSE(items[0].mark_out_ms.has_value());
	EXPECT_EQ(items[0].image_duration_ms, default_image_duration_ms);
	EXPECT_EQ(items[1].mark_in_ms, 5'000);
	EXPECT_FALSE(items[1].mark_out_ms.has_value());
	EXPECT_EQ(items[2].mark_in_ms, 0);
	EXPECT_FALSE(items[2].mark_out_ms.has_value());
	EXPECT_EQ(items[3].image_duration_ms, min_image_duration_ms);
}

} // namespace
} // namespace playoutforge::core
