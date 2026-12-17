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

#include <playoutforge/core/media_library.hpp>

#include <gtest/gtest.h>

#include <filesystem>

namespace playoutforge::core {
namespace {

MediaAsset video(const std::string &path, std::int64_t duration_ms = 60'000)
{
	auto asset = make_media_asset(path);
	EXPECT_TRUE(asset) << path;
	MediaAsset result = asset.value();
	result.metadata.duration_ms = duration_ms;
	return result;
}

TEST(MediaKindTest, ClassifiesSupportedExtensionsIgnoringCase)
{
	EXPECT_EQ(media_kind_from_path("C:/media/show.MP4"), MediaKind::video);
	EXPECT_EQ(media_kind_from_path("C:\\media\\promo.mkv"), MediaKind::video);
	EXPECT_EQ(media_kind_from_path("/music/track.flac"), MediaKind::audio);
	EXPECT_EQ(media_kind_from_path("logo.PNG"), MediaKind::image);
	EXPECT_EQ(media_kind_from_path("notes.txt"), MediaKind::unknown);
	EXPECT_EQ(media_kind_from_path("no_extension"), MediaKind::unknown);
	EXPECT_EQ(media_kind_from_path("folder.mp4/file"), MediaKind::unknown);
	EXPECT_EQ(media_kind_from_path("trailing."), MediaKind::unknown);
}

TEST(MediaAssetTest, MakeAssetUsesFileNameAsTitle)
{
	auto asset = make_media_asset("D:/clips/Morning Show.mov");
	ASSERT_TRUE(asset);
	EXPECT_EQ(asset.value().title, "Morning Show");
	EXPECT_EQ(asset.value().kind, MediaKind::video);
	EXPECT_EQ(asset.value().status, MediaStatus::pending);
	EXPECT_FALSE(asset.value().id.empty());
	EXPECT_FALSE(make_media_asset("readme.txt"));
	EXPECT_FALSE(make_media_asset(""));
}

TEST(MediaAssetTest, TrimmingIsValidatedAndChangesEffectiveDuration)
{
	MediaAsset asset = video("clip.mp4", 60'000);
	EXPECT_EQ(effective_duration_ms(asset), 60'000);

	ASSERT_TRUE(set_marks(asset, 5'000, 50'000));
	EXPECT_EQ(effective_duration_ms(asset), 45'000);

	ASSERT_TRUE(set_marks(asset, 10'000, std::nullopt));
	EXPECT_EQ(effective_duration_ms(asset), 50'000);

	EXPECT_FALSE(set_marks(asset, -1, std::nullopt));
	EXPECT_FALSE(set_marks(asset, 20'000, 20'000));
	EXPECT_FALSE(set_marks(asset, 30'000, 10'000));
	EXPECT_FALSE(set_marks(asset, 60'000, std::nullopt));
	EXPECT_FALSE(set_marks(asset, 0, 61'000));
	// Rejected changes leave the previous marks in place.
	EXPECT_EQ(asset.mark_in_ms, 10'000);
	EXPECT_FALSE(asset.mark_out_ms.has_value());
}

TEST(MediaAssetTest, MarkOutAtTheEndMeansUntilTheEnd)
{
	MediaAsset asset = video("clip.mp4", 60'000);
	ASSERT_TRUE(set_marks(asset, 0, 60'000));
	EXPECT_FALSE(asset.mark_out_ms.has_value());
}

TEST(MediaAssetTest, UnknownDurationAllowsMarksButReportsZeroLengthWithoutMarkOut)
{
	MediaAsset asset = video("stream.ts", 0);
	EXPECT_EQ(effective_duration_ms(asset), 0);
	ASSERT_TRUE(set_marks(asset, 1'000, 9'000));
	EXPECT_EQ(effective_duration_ms(asset), 8'000);
}

TEST(MediaAssetTest, ImagesUseConfigurableDurationAndCannotBeTrimmed)
{
	auto image = make_media_asset("slate.png");
	ASSERT_TRUE(image);
	MediaAsset asset = image.value();
	EXPECT_EQ(effective_duration_ms(asset), default_image_duration_ms);
	ASSERT_TRUE(set_image_duration(asset, 4'500));
	EXPECT_EQ(effective_duration_ms(asset), 4'500);
	EXPECT_FALSE(set_image_duration(asset, 0));
	EXPECT_FALSE(set_marks(asset, 0, 1'000));

	MediaAsset clip = video("clip.mp4");
	EXPECT_FALSE(set_image_duration(clip, 5'000));
}

TEST(SamePathTest, IgnoresCaseAndSlashDirection)
{
	EXPECT_TRUE(same_path("C:/Media/Clip.mp4", "c:\\media\\clip.MP4"));
	EXPECT_FALSE(same_path("C:/Media/Clip.mp4", "C:/Media/Clip2.mp4"));
}

TEST(LibraryFilterTest, MatchesTextKindStatusAndCategory)
{
	MediaAsset asset = video("D:/News/Evening Bulletin.mp4");
	asset.category = "News";
	asset.status = MediaStatus::ok;

	EXPECT_TRUE(matches(asset, {}));
	EXPECT_TRUE(matches(asset, {.text = "bulletin"}));
	EXPECT_TRUE(matches(asset, {.text = "d:/news"}));
	EXPECT_FALSE(matches(asset, {.text = "sport"}));
	EXPECT_TRUE(matches(asset, {.kind = MediaKind::video}));
	EXPECT_FALSE(matches(asset, {.kind = MediaKind::audio}));
	EXPECT_FALSE(matches(asset, {.status = MediaStatus::missing}));
	EXPECT_TRUE(matches(asset, {.category = "News"}));
	EXPECT_FALSE(matches(asset, {.category = "Ads"}));
}

TEST(MediaLibraryTest, RejectsTheSameFileTwice)
{
	MediaLibrary library;
	ASSERT_TRUE(library.add(video("C:/a/clip.mp4")));
	EXPECT_FALSE(library.add(video("c:\\A\\CLIP.mp4")));
	EXPECT_EQ(library.size(), 1u);
}

TEST(MediaLibraryTest, UpdateRemoveAndFind)
{
	MediaLibrary library;
	MediaAsset asset = video("clip.mp4");
	ASSERT_TRUE(library.add(asset));

	asset.category = "Promos";
	ASSERT_TRUE(library.update(asset));
	EXPECT_EQ(library.find(asset.id)->category, "Promos");
	EXPECT_EQ(library.find_by_path("CLIP.mp4"), library.find(asset.id));

	ASSERT_TRUE(library.remove(asset.id));
	EXPECT_EQ(library.find(asset.id), nullptr);
	EXPECT_FALSE(library.remove(asset.id));
}

TEST(MediaLibraryTest, RelinkKeepsMarksAndResetsInspection)
{
	MediaLibrary library;
	MediaAsset asset = video("old/clip.mp4");
	ASSERT_TRUE(set_marks(asset, 2'000, 8'000));
	asset.status = MediaStatus::missing;
	asset.fingerprint = "abc";
	ASSERT_TRUE(library.add(asset));
	ASSERT_TRUE(library.add(video("other.mp4")));

	ASSERT_TRUE(library.relink(asset.id, "new/clip.mp4"));
	const MediaAsset *relinked = library.find(asset.id);
	EXPECT_EQ(relinked->path, "new/clip.mp4");
	EXPECT_EQ(relinked->status, MediaStatus::pending);
	EXPECT_TRUE(relinked->fingerprint.empty());
	EXPECT_EQ(relinked->mark_in_ms, 2'000);
	EXPECT_EQ(relinked->mark_out_ms, 8'000);

	EXPECT_FALSE(library.relink(asset.id, "other.mp4"));
	EXPECT_FALSE(library.relink(asset.id, "notes.txt"));
	EXPECT_FALSE(library.relink("missing-id", "x.mp4"));
}

TEST(MediaLibraryTest, GroupsDuplicatesByFingerprint)
{
	MediaLibrary library;
	MediaAsset a = video("a.mp4");
	MediaAsset b = video("copy of a.mp4");
	MediaAsset c = video("c.mp4");
	MediaAsset d = video("d.mp4");
	a.fingerprint = b.fingerprint = "same";
	c.fingerprint = "different";
	for (const MediaAsset &asset : {a, b, c, d})
		ASSERT_TRUE(library.add(asset));

	const auto groups = library.duplicate_groups();
	ASSERT_EQ(groups.size(), 1u);
	EXPECT_EQ(groups[0], (std::vector<std::string>{a.id, b.id}));
}

TEST(MediaLibraryTest, WatchFoldersAreUnique)
{
	MediaLibrary library;
	ASSERT_TRUE(library.add_watch_folder("D:/Incoming"));
	EXPECT_FALSE(library.add_watch_folder("d:\\incoming"));
	EXPECT_FALSE(library.add_watch_folder(""));
	library.remove_watch_folder("D:/INCOMING");
	EXPECT_TRUE(library.watch_folders().empty());
}

TEST(MediaLibraryStorageTest, RoundTripsEverything)
{
	MediaLibrary library;
	MediaAsset clip = video("D:/media/Show \"One\".mp4", 90'500);
	ASSERT_TRUE(set_marks(clip, 1'250, 80'000));
	clip.category = "Shows";
	clip.status = MediaStatus::ok;
	clip.fingerprint = "f00d";
	clip.poster_ms = 12'000;
	clip.metadata = {.duration_ms = 90'500,
			 .width = 1920,
			 .height = 1080,
			 .frame_rate = 29.97,
			 .audio_channels = 2,
			 .sample_rate = 48'000,
			 .bitrate = 8'000'000,
			 .file_size = 123'456'789,
			 .modified = 1'796'400'000};
	auto image = make_media_asset("D:/media/logo.png");
	ASSERT_TRUE(image);
	MediaAsset logo = image.value();
	ASSERT_TRUE(set_image_duration(logo, 3'000));
	logo.status = MediaStatus::missing;
	logo.status_detail = "file not found";
	ASSERT_TRUE(library.add(clip));
	ASSERT_TRUE(library.add(logo));
	ASSERT_TRUE(library.add_watch_folder("D:/Incoming"));

	auto restored = deserialize_library(serialize_library(library));
	ASSERT_TRUE(restored) << restored.error().message;
	EXPECT_EQ(restored.value(), library);
}

TEST(MediaLibraryStorageTest, RejectsMalformedDocuments)
{
	for (const char *document :
	     {"", "[]", "{}", R"({"version":2,"assets":[]})", R"({"version":1,"assets":{}})",
	      R"({"version":1,"assets":[1]})", R"({"version":1,"assets":[{"id":"a"}]})",
	      R"({"version":1,"assets":[{"id":"a","path":"notes.txt"}]})",
	      R"({"version":1,"assets":[{"id":"a","path":"x.mp4"},{"id":"a","path":"y.mp4"}]})"}) {
		EXPECT_FALSE(deserialize_library(document)) << document;
	}
	EXPECT_TRUE(deserialize_library(R"({"version":1,"assets":[{"id":"a","path":"x.mp4"}]})"));
}

TEST(MediaLibraryStorageTest, SavesAndLoadsFromDisk)
{
	const auto file = std::filesystem::temp_directory_path() / "playoutforge-library-test" / "library.json";
	std::filesystem::remove_all(file.parent_path());

	EXPECT_EQ(load_library(file).error().code, ErrorCode::not_found);

	MediaLibrary library;
	ASSERT_TRUE(library.add(video("clip.mp4")));
	ASSERT_TRUE(save_library(file, library));
	auto loaded = load_library(file);
	ASSERT_TRUE(loaded);
	EXPECT_EQ(loaded.value(), library);

	std::filesystem::remove_all(file.parent_path());
}

} // namespace
} // namespace playoutforge::core
