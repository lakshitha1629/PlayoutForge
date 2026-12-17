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

#include <playoutforge/core/result.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace playoutforge::core {

enum class MediaKind { unknown, video, audio, image };
enum class MediaStatus {
	pending,    // not inspected yet
	ok,         // present, readable, metadata available
	warning,    // present and readable, but metadata could not be read (possibly damaged or unsupported codec)
	missing,    // file does not exist
	unreadable, // file exists but cannot be opened
};

std::string_view to_string(MediaKind kind) noexcept;
std::optional<MediaKind> media_kind_from_string(std::string_view text) noexcept;
std::string_view to_string(MediaStatus status) noexcept;
std::optional<MediaStatus> media_status_from_string(std::string_view text) noexcept;

// Classifies a file by extension. Only formats that OBS's media and image
// sources play are recognised; everything else is `unknown`.
MediaKind media_kind_from_path(std::string_view utf8_path) noexcept;

struct MediaMetadata {
	std::int64_t duration_ms = 0; // 0 = unknown
	int width = 0;
	int height = 0;
	double frame_rate = 0.0;
	int audio_channels = 0;
	int sample_rate = 0;
	std::int64_t bitrate = 0; // bits per second
	std::int64_t file_size = 0;
	std::int64_t modified = 0; // seconds since the epoch

	friend bool operator==(const MediaMetadata &, const MediaMetadata &) = default;
};

inline constexpr std::int64_t default_image_duration_ms = 10'000;
inline constexpr std::int64_t min_image_duration_ms = 100;
inline constexpr std::int64_t max_image_duration_ms = 24ll * 60 * 60 * 1000;

// An item in the media library. Trimming is non-destructive: marks are
// stored here and the source file is never modified.
struct MediaAsset {
	std::string id;
	std::string path; // UTF-8
	std::string title;
	MediaKind kind = MediaKind::unknown;
	std::string category;
	MediaStatus status = MediaStatus::pending;
	std::string status_detail;
	MediaMetadata metadata;
	// Content fingerprint used for duplicate detection (empty = not computed).
	std::string fingerprint;
	std::int64_t mark_in_ms = 0;
	std::optional<std::int64_t> mark_out_ms;
	std::int64_t image_duration_ms = default_image_duration_ms;
	std::optional<std::int64_t> poster_ms;
	std::int64_t added = 0; // seconds since the epoch

	friend bool operator==(const MediaAsset &, const MediaAsset &) = default;
};

// Builds a pending asset for a supported file.
Result<MediaAsset> make_media_asset(std::string_view utf8_path);

// Play length after trimming (images: their configured duration). 0 when unknown.
std::int64_t effective_duration_ms(const MediaAsset &asset) noexcept;

// Sets the trim marks. `out` unset means "until the end". Rejects marks that
// are negative, reversed, or beyond a known duration.
Result<void> set_marks(MediaAsset &asset, std::int64_t in_ms, std::optional<std::int64_t> out_ms);
Result<void> set_image_duration(MediaAsset &asset, std::int64_t duration_ms);

// True when two UTF-8 paths name the same file (case-insensitive, either slash).
bool same_path(std::string_view a, std::string_view b) noexcept;

struct LibraryFilter {
	std::string text; // matched against title, path and category, ignoring case
	std::optional<MediaKind> kind;
	std::optional<MediaStatus> status;
	std::string category; // exact match when not empty

	friend bool operator==(const LibraryFilter &, const LibraryFilter &) = default;
};

bool matches(const MediaAsset &asset, const LibraryFilter &filter);

class MediaLibrary {
public:
	[[nodiscard]] const std::vector<MediaAsset> &assets() const noexcept { return assets_; }
	[[nodiscard]] std::size_t size() const noexcept { return assets_.size(); }

	// Rejects invalid assets, duplicate ids and files already in the library.
	Result<void> add(MediaAsset asset);
	Result<void> remove(std::string_view id);
	// Replaces the asset with the same id (for metadata and mark updates).
	Result<void> update(MediaAsset asset);
	// Points an asset at a new file and marks it for re-inspection.
	Result<void> relink(std::string_view id, std::string_view new_path);

	[[nodiscard]] const MediaAsset *find(std::string_view id) const noexcept;
	[[nodiscard]] const MediaAsset *find_by_path(std::string_view path) const noexcept;

	// Groups of asset ids that share a content fingerprint (two or more each).
	[[nodiscard]] std::vector<std::vector<std::string>> duplicate_groups() const;
	[[nodiscard]] std::vector<std::string> categories() const;

	[[nodiscard]] const std::vector<std::string> &watch_folders() const noexcept { return watch_folders_; }
	Result<void> add_watch_folder(std::string_view path);
	void remove_watch_folder(std::string_view path);

	friend bool operator==(const MediaLibrary &, const MediaLibrary &) = default;

private:
	std::vector<MediaAsset> assets_;
	std::vector<std::string> watch_folders_;
};

inline constexpr int library_format_version = 1;

std::string serialize_library(const MediaLibrary &library);
Result<MediaLibrary> deserialize_library(std::string_view json);
Result<void> save_library(const std::filesystem::path &file, const MediaLibrary &library);
Result<MediaLibrary> load_library(const std::filesystem::path &file);

} // namespace playoutforge::core
