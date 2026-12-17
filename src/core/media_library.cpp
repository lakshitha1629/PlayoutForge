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
#include <playoutforge/core/playlist.hpp>

#include "file_io.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <set>
#include <type_traits>

namespace playoutforge::core {

namespace {

using json = nlohmann::json;

constexpr std::array video_extensions = {"mp4", "m4v", "mov",  "mkv", "webm", "avi", "flv",
					 "ts",  "mts", "m2ts", "mpg", "mpeg", "wmv"};
constexpr std::array audio_extensions = {"mp3", "wav", "aac", "m4a", "flac", "ogg", "opus", "wma"};
constexpr std::array image_extensions = {"png", "jpg", "jpeg", "bmp", "gif", "webp", "tga"};

char ascii_lower(char c) noexcept
{
	return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string lower(std::string_view text)
{
	std::string result(text);
	std::transform(result.begin(), result.end(), result.begin(), ascii_lower);
	return result;
}

bool contains_ignoring_case(std::string_view haystack, std::string_view needle)
{
	return lower(haystack).find(lower(needle)) != std::string::npos;
}

template<typename T> T value_or(const json &object, const char *key, T fallback)
{
	const auto it = object.find(key);
	if (it == object.end())
		return fallback;
	if constexpr (std::is_same_v<T, bool>) {
		return it->is_boolean() ? it->get<bool>() : fallback;
	} else if constexpr (std::is_same_v<T, int>) {
		return it->is_number_integer() ? it->get<int>() : fallback;
	} else if constexpr (std::is_same_v<T, std::int64_t>) {
		return it->is_number_integer() ? it->get<std::int64_t>() : fallback;
	} else if constexpr (std::is_same_v<T, double>) {
		return it->is_number() ? it->get<double>() : fallback;
	} else {
		return it->is_string() ? it->get<std::string>() : fallback;
	}
}

std::int64_t now_seconds()
{
	return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
		.count();
}

} // namespace

std::string_view to_string(MediaKind kind) noexcept
{
	switch (kind) {
	case MediaKind::video:
		return "video";
	case MediaKind::audio:
		return "audio";
	case MediaKind::image:
		return "image";
	case MediaKind::unknown:
		break;
	}
	return "unknown";
}

std::optional<MediaKind> media_kind_from_string(std::string_view text) noexcept
{
	for (MediaKind kind : {MediaKind::unknown, MediaKind::video, MediaKind::audio, MediaKind::image}) {
		if (to_string(kind) == text)
			return kind;
	}
	return std::nullopt;
}

std::string_view to_string(MediaStatus status) noexcept
{
	switch (status) {
	case MediaStatus::pending:
		return "pending";
	case MediaStatus::ok:
		return "ok";
	case MediaStatus::warning:
		return "warning";
	case MediaStatus::missing:
		return "missing";
	case MediaStatus::unreadable:
		return "unreadable";
	}
	return "pending";
}

std::optional<MediaStatus> media_status_from_string(std::string_view text) noexcept
{
	for (MediaStatus status : {MediaStatus::pending, MediaStatus::ok, MediaStatus::warning, MediaStatus::missing,
				   MediaStatus::unreadable}) {
		if (to_string(status) == text)
			return status;
	}
	return std::nullopt;
}

MediaKind media_kind_from_path(std::string_view utf8_path) noexcept
{
	const auto separator = utf8_path.find_last_of("/\\");
	const std::string_view name = separator == std::string_view::npos ? utf8_path : utf8_path.substr(separator + 1);
	const auto dot = name.find_last_of('.');
	if (dot == std::string_view::npos || dot + 1 >= name.size())
		return MediaKind::unknown;

	const std::string extension = lower(name.substr(dot + 1));
	auto in = [&extension](const auto &list) {
		return std::find(list.begin(), list.end(), extension) != list.end();
	};
	if (in(video_extensions))
		return MediaKind::video;
	if (in(audio_extensions))
		return MediaKind::audio;
	if (in(image_extensions))
		return MediaKind::image;
	return MediaKind::unknown;
}

Result<MediaAsset> make_media_asset(std::string_view utf8_path)
{
	if (utf8_path.empty())
		return make_error(ErrorCode::invalid_argument, "path is empty");

	const MediaKind kind = media_kind_from_path(utf8_path);
	if (kind == MediaKind::unknown)
		return make_error(ErrorCode::invalid_argument, "unsupported file type: " + std::string(utf8_path));

	auto item = make_media_item(utf8_path);
	if (!item)
		return item.error();

	MediaAsset asset;
	asset.id = generate_id();
	asset.path = std::string(utf8_path);
	asset.title = item.value().title;
	asset.kind = kind;
	asset.added = now_seconds();
	return asset;
}

std::int64_t effective_duration_ms(const MediaAsset &asset) noexcept
{
	if (asset.kind == MediaKind::image)
		return asset.image_duration_ms;

	const std::int64_t end = asset.mark_out_ms.value_or(asset.metadata.duration_ms);
	if (end <= 0)
		return 0;
	return std::max<std::int64_t>(0, end - asset.mark_in_ms);
}

Result<void> set_marks(MediaAsset &asset, std::int64_t in_ms, std::optional<std::int64_t> out_ms)
{
	if (asset.kind == MediaKind::image)
		return make_error(ErrorCode::invalid_argument, "images cannot be trimmed; set their duration instead");
	if (in_ms < 0 || (out_ms && *out_ms < 0))
		return make_error(ErrorCode::invalid_argument, "marks cannot be negative");
	if (out_ms && *out_ms <= in_ms)
		return make_error(ErrorCode::invalid_argument, "Mark Out must be after Mark In");

	const std::int64_t duration = asset.metadata.duration_ms;
	if (duration > 0) {
		if (in_ms >= duration)
			return make_error(ErrorCode::invalid_argument, "Mark In is beyond the end of the media");
		if (out_ms && *out_ms > duration)
			return make_error(ErrorCode::invalid_argument, "Mark Out is beyond the end of the media");
	}

	asset.mark_in_ms = in_ms;
	// A Mark Out at the very end is the same as no Mark Out.
	asset.mark_out_ms = (out_ms && duration > 0 && *out_ms == duration) ? std::nullopt : out_ms;
	return {};
}

Result<void> set_image_duration(MediaAsset &asset, std::int64_t duration_ms)
{
	if (asset.kind != MediaKind::image)
		return make_error(ErrorCode::invalid_argument, "only images have a configurable duration");
	if (duration_ms < min_image_duration_ms || duration_ms > max_image_duration_ms)
		return make_error(ErrorCode::invalid_argument,
				  "image duration must be between 0.1 seconds and 24 hours");
	asset.image_duration_ms = duration_ms;
	return {};
}

bool same_path(std::string_view a, std::string_view b) noexcept
{
	if (a.size() != b.size())
		return false;
	for (std::size_t i = 0; i < a.size(); ++i) {
		char x = ascii_lower(a[i]);
		char y = ascii_lower(b[i]);
		if (x == '\\')
			x = '/';
		if (y == '\\')
			y = '/';
		if (x != y)
			return false;
	}
	return true;
}

bool matches(const MediaAsset &asset, const LibraryFilter &filter)
{
	if (filter.kind && asset.kind != *filter.kind)
		return false;
	if (filter.status && asset.status != *filter.status)
		return false;
	if (!filter.category.empty() && asset.category != filter.category)
		return false;
	if (filter.text.empty())
		return true;
	return contains_ignoring_case(asset.title, filter.text) || contains_ignoring_case(asset.path, filter.text) ||
	       contains_ignoring_case(asset.category, filter.text);
}

Result<void> MediaLibrary::add(MediaAsset asset)
{
	if (asset.id.empty() || asset.path.empty())
		return make_error(ErrorCode::invalid_argument, "media asset needs an id and a path");
	if (asset.kind == MediaKind::unknown)
		return make_error(ErrorCode::invalid_argument, "unsupported file type: " + asset.path);
	if (find(asset.id))
		return make_error(ErrorCode::invalid_argument, "duplicate media id: " + asset.id);
	if (find_by_path(asset.path))
		return make_error(ErrorCode::invalid_argument, "already in the library: " + asset.path);
	assets_.push_back(std::move(asset));
	return {};
}

Result<void> MediaLibrary::remove(std::string_view id)
{
	const auto it = std::find_if(assets_.begin(), assets_.end(), [id](const MediaAsset &a) { return a.id == id; });
	if (it == assets_.end())
		return make_error(ErrorCode::not_found, "no media with id " + std::string(id));
	assets_.erase(it);
	return {};
}

Result<void> MediaLibrary::update(MediaAsset asset)
{
	const auto it = std::find_if(assets_.begin(), assets_.end(),
				     [&asset](const MediaAsset &a) { return a.id == asset.id; });
	if (it == assets_.end())
		return make_error(ErrorCode::not_found, "no media with id " + asset.id);
	if (const MediaAsset *other = find_by_path(asset.path); other && other->id != asset.id)
		return make_error(ErrorCode::invalid_argument, "another library item uses " + asset.path);
	*it = std::move(asset);
	return {};
}

Result<void> MediaLibrary::relink(std::string_view id, std::string_view new_path)
{
	const MediaAsset *current = find(id);
	if (!current)
		return make_error(ErrorCode::not_found, "no media with id " + std::string(id));

	const MediaKind kind = media_kind_from_path(new_path);
	if (kind == MediaKind::unknown)
		return make_error(ErrorCode::invalid_argument, "unsupported file type: " + std::string(new_path));
	if (const MediaAsset *other = find_by_path(new_path); other && other->id != id)
		return make_error(ErrorCode::invalid_argument, "already in the library: " + std::string(new_path));

	MediaAsset asset = *current;
	asset.path = std::string(new_path);
	asset.kind = kind;
	asset.status = MediaStatus::pending;
	asset.status_detail.clear();
	asset.metadata = {};
	asset.fingerprint.clear();
	if (kind == MediaKind::image) {
		asset.mark_in_ms = 0;
		asset.mark_out_ms.reset();
	}
	return update(std::move(asset));
}

const MediaAsset *MediaLibrary::find(std::string_view id) const noexcept
{
	for (const MediaAsset &asset : assets_) {
		if (asset.id == id)
			return &asset;
	}
	return nullptr;
}

const MediaAsset *MediaLibrary::find_by_path(std::string_view path) const noexcept
{
	for (const MediaAsset &asset : assets_) {
		if (same_path(asset.path, path))
			return &asset;
	}
	return nullptr;
}

std::vector<std::vector<std::string>> MediaLibrary::duplicate_groups() const
{
	std::map<std::string, std::vector<std::string>> by_fingerprint;
	for (const MediaAsset &asset : assets_) {
		if (!asset.fingerprint.empty())
			by_fingerprint[asset.fingerprint].push_back(asset.id);
	}
	std::vector<std::vector<std::string>> groups;
	for (auto &[fingerprint, ids] : by_fingerprint) {
		if (ids.size() > 1)
			groups.push_back(std::move(ids));
	}
	return groups;
}

std::vector<std::string> MediaLibrary::categories() const
{
	std::set<std::string> names;
	for (const MediaAsset &asset : assets_) {
		if (!asset.category.empty())
			names.insert(asset.category);
	}
	return {names.begin(), names.end()};
}

Result<void> MediaLibrary::add_watch_folder(std::string_view path)
{
	if (path.empty())
		return make_error(ErrorCode::invalid_argument, "folder path is empty");
	for (const std::string &existing : watch_folders_) {
		if (same_path(existing, path))
			return make_error(ErrorCode::invalid_argument, "folder is already watched");
	}
	watch_folders_.emplace_back(path);
	return {};
}

void MediaLibrary::remove_watch_folder(std::string_view path)
{
	std::erase_if(watch_folders_, [path](const std::string &existing) { return same_path(existing, path); });
}

std::string serialize_library(const MediaLibrary &library)
{
	json items = json::array();
	for (const MediaAsset &asset : library.assets()) {
		json item = {
			{"id", asset.id},
			{"path", asset.path},
			{"title", asset.title},
			{"kind", to_string(asset.kind)},
			{"category", asset.category},
			{"status", to_string(asset.status)},
			{"status_detail", asset.status_detail},
			{"fingerprint", asset.fingerprint},
			{"mark_in_ms", asset.mark_in_ms},
			{"image_duration_ms", asset.image_duration_ms},
			{"added", asset.added},
			{"metadata",
			 {{"duration_ms", asset.metadata.duration_ms},
			  {"width", asset.metadata.width},
			  {"height", asset.metadata.height},
			  {"frame_rate", asset.metadata.frame_rate},
			  {"audio_channels", asset.metadata.audio_channels},
			  {"sample_rate", asset.metadata.sample_rate},
			  {"bitrate", asset.metadata.bitrate},
			  {"file_size", asset.metadata.file_size},
			  {"modified", asset.metadata.modified}}},
		};
		if (asset.mark_out_ms)
			item["mark_out_ms"] = *asset.mark_out_ms;
		if (asset.poster_ms)
			item["poster_ms"] = *asset.poster_ms;
		items.push_back(std::move(item));
	}
	return json{{"version", library_format_version}, {"assets", items}, {"watch_folders", library.watch_folders()}}
		.dump(2);
}

Result<MediaLibrary> deserialize_library(std::string_view text)
{
	const json document = json::parse(text, nullptr, false);
	if (document.is_discarded() || !document.is_object())
		return make_error(ErrorCode::parse_error, "library file is not a valid JSON object");
	if (value_or(document, "version", 0) != library_format_version)
		return make_error(ErrorCode::parse_error, "unsupported library format version");
	const auto assets = document.find("assets");
	if (assets == document.end() || !assets->is_array())
		return make_error(ErrorCode::parse_error, "library file has no asset list");

	MediaLibrary library;
	for (const json &item : *assets) {
		if (!item.is_object())
			return make_error(ErrorCode::parse_error, "library entry is not an object");

		MediaAsset asset;
		asset.id = value_or(item, "id", std::string());
		asset.path = value_or(item, "path", std::string());
		asset.title = value_or(item, "title", std::string());
		asset.kind = media_kind_from_string(value_or(item, "kind", std::string())).value_or(MediaKind::unknown);
		if (asset.kind == MediaKind::unknown)
			asset.kind = media_kind_from_path(asset.path);
		asset.category = value_or(item, "category", std::string());
		asset.status =
			media_status_from_string(value_or(item, "status", std::string())).value_or(MediaStatus::pending);
		asset.status_detail = value_or(item, "status_detail", std::string());
		asset.fingerprint = value_or(item, "fingerprint", std::string());
		asset.mark_in_ms = std::max<std::int64_t>(0, value_or(item, "mark_in_ms", std::int64_t{0}));
		if (item.contains("mark_out_ms") && item["mark_out_ms"].is_number_integer())
			asset.mark_out_ms = item["mark_out_ms"].get<std::int64_t>();
		if (asset.mark_out_ms && *asset.mark_out_ms <= asset.mark_in_ms)
			asset.mark_out_ms.reset();
		asset.image_duration_ms = std::clamp(value_or(item, "image_duration_ms", default_image_duration_ms),
						     min_image_duration_ms, max_image_duration_ms);
		if (item.contains("poster_ms") && item["poster_ms"].is_number_integer())
			asset.poster_ms = std::max<std::int64_t>(0, item["poster_ms"].get<std::int64_t>());
		asset.added = value_or(item, "added", std::int64_t{0});

		if (const auto metadata = item.find("metadata"); metadata != item.end() && metadata->is_object()) {
			asset.metadata.duration_ms =
				std::max<std::int64_t>(0, value_or(*metadata, "duration_ms", std::int64_t{0}));
			asset.metadata.width = std::max(0, value_or(*metadata, "width", 0));
			asset.metadata.height = std::max(0, value_or(*metadata, "height", 0));
			asset.metadata.frame_rate = std::max(0.0, value_or(*metadata, "frame_rate", 0.0));
			asset.metadata.audio_channels = std::max(0, value_or(*metadata, "audio_channels", 0));
			asset.metadata.sample_rate = std::max(0, value_or(*metadata, "sample_rate", 0));
			asset.metadata.bitrate =
				std::max<std::int64_t>(0, value_or(*metadata, "bitrate", std::int64_t{0}));
			asset.metadata.file_size =
				std::max<std::int64_t>(0, value_or(*metadata, "file_size", std::int64_t{0}));
			asset.metadata.modified = value_or(*metadata, "modified", std::int64_t{0});
		}

		if (auto added = library.add(std::move(asset)); !added)
			return make_error(ErrorCode::parse_error, "invalid library entry: " + added.error().message);
	}

	if (const auto folders = document.find("watch_folders"); folders != document.end() && folders->is_array()) {
		for (const json &folder : *folders) {
			if (folder.is_string())
				(void)library.add_watch_folder(folder.get<std::string>());
		}
	}
	return library;
}

Result<void> save_library(const std::filesystem::path &file, const MediaLibrary &library)
{
	return detail::write_file_atomically(file, serialize_library(library));
}

Result<MediaLibrary> load_library(const std::filesystem::path &file)
{
	auto text = detail::read_text_file(file);
	if (!text)
		return text.error();
	return deserialize_library(text.value());
}

} // namespace playoutforge::core
