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

#include <nlohmann/json.hpp>

#include "file_io.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <sstream>

namespace playoutforge::core {

namespace {

using json = nlohmann::json;

Error parse_error(std::string message)
{
	return make_error(ErrorCode::parse_error, std::move(message));
}

Result<std::string> required_string(const json &object, const char *key)
{
	const auto it = object.find(key);
	if (it == object.end() || !it->is_string())
		return parse_error(std::string("missing or invalid string field '") + key + "'");
	return it->get<std::string>();
}

std::optional<std::int64_t> optional_integer(const json &object, const char *key)
{
	const auto it = object.find(key);
	if (it == object.end() || !it->is_number_integer())
		return std::nullopt;
	return it->get<std::int64_t>();
}

// Trim marks and image duration are optional: files written before they existed
// have none. Unusable values fall back to playing the whole file.
void read_timing(const json &entry, MediaItem &item)
{
	item.mark_in_ms = std::max<std::int64_t>(0, optional_integer(entry, "mark_in_ms").value_or(0));
	item.mark_out_ms = optional_integer(entry, "mark_out_ms");
	if (item.mark_out_ms && *item.mark_out_ms <= item.mark_in_ms)
		item.mark_out_ms.reset();
	item.image_duration_ms =
		std::clamp(optional_integer(entry, "image_duration_ms").value_or(default_image_duration_ms),
			   min_image_duration_ms, max_image_duration_ms);
}

std::string trim(std::string_view text)
{
	const auto first = text.find_first_not_of(" \t\r\n");
	if (first == std::string_view::npos)
		return {};
	const auto last = text.find_last_not_of(" \t\r\n");
	return std::string(text.substr(first, last - first + 1));
}

std::filesystem::path utf8_path(std::string_view text)
{
	return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

std::string path_to_utf8(const std::filesystem::path &path)
{
	const std::u8string u8 = path.u8string();
	return std::string(u8.begin(), u8.end());
}

} // namespace

std::string serialize_playlist(const Playlist &playlist)
{
	json items = json::array();
	for (const MediaItem &item : playlist.items()) {
		json entry = {{"id", item.id}, {"path", item.path}, {"title", item.title}};
		if (item.mark_in_ms > 0)
			entry["mark_in_ms"] = item.mark_in_ms;
		if (item.mark_out_ms)
			entry["mark_out_ms"] = *item.mark_out_ms;
		if (media_kind_from_path(item.path) == MediaKind::image)
			entry["image_duration_ms"] = item.image_duration_ms;
		items.push_back(std::move(entry));
	}

	const json document = {
		{"version", playlist_format_version},
		{"playlist",
		 {{"id", playlist.id()},
		  {"name", playlist.name()},
		  {"repeat", std::string(to_string(playlist.repeat_mode()))},
		  {"shuffle", playlist.shuffle()},
		  {"items", std::move(items)}}},
	};
	return document.dump(2);
}

Result<Playlist> deserialize_playlist(std::string_view text)
{
	const json document = json::parse(text, nullptr, false);
	if (document.is_discarded() || !document.is_object())
		return parse_error("playlist file is not valid JSON");

	const auto version = document.find("version");
	if (version == document.end() || !version->is_number_integer())
		return parse_error("playlist file has no format version");
	if (version->get<int>() < 1 || version->get<int>() > playlist_format_version)
		return parse_error("unsupported playlist format version " + std::to_string(version->get<int>()));

	const auto body = document.find("playlist");
	if (body == document.end() || !body->is_object())
		return parse_error("playlist file has no playlist object");

	auto id = required_string(*body, "id");
	if (!id)
		return id.error();
	auto name = required_string(*body, "name");
	if (!name)
		return name.error();
	auto repeat_text = required_string(*body, "repeat");
	if (!repeat_text)
		return repeat_text.error();
	const auto repeat = repeat_mode_from_string(repeat_text.value());
	if (!repeat)
		return parse_error("invalid repeat mode '" + repeat_text.value() + "'");

	const auto shuffle = body->find("shuffle");
	if (shuffle == body->end() || !shuffle->is_boolean())
		return parse_error("missing or invalid boolean field 'shuffle'");

	const auto items = body->find("items");
	if (items == body->end() || !items->is_array())
		return parse_error("missing or invalid array field 'items'");

	Playlist playlist(std::move(name).value());
	playlist.set_id(std::move(id).value());
	playlist.set_repeat_mode(*repeat);
	playlist.set_shuffle(shuffle->get<bool>());

	for (const json &entry : *items) {
		if (!entry.is_object())
			return parse_error("playlist item is not an object");

		auto item_id = required_string(entry, "id");
		if (!item_id)
			return item_id.error();
		auto path = required_string(entry, "path");
		if (!path)
			return path.error();
		auto title = required_string(entry, "title");
		if (!title)
			return title.error();

		MediaItem item;
		item.id = std::move(item_id).value();
		item.path = std::move(path).value();
		item.title = std::move(title).value();
		read_timing(entry, item);

		auto added = playlist.add(std::move(item));
		if (!added)
			return parse_error("invalid playlist item: " + added.error().message);
	}

	return playlist;
}

Result<void> save_playlist(const std::filesystem::path &file, const Playlist &playlist)
{
	return detail::write_file_atomically(file, serialize_playlist(playlist));
}

Result<Playlist> load_playlist(const std::filesystem::path &file)
{
	auto text = detail::read_text_file(file);
	if (!text)
		return text.error();
	return deserialize_playlist(text.value());
}

std::string export_m3u(const Playlist &playlist)
{
	std::ostringstream out;
	out << "#EXTM3U\n";
	for (const MediaItem &item : playlist.items()) {
		out << "#EXTINF:-1," << item.title << '\n';
		out << item.path << '\n';
	}
	return out.str();
}

Result<Playlist> import_m3u(std::string_view text, std::string name, const std::filesystem::path &base_directory)
{
	// Skip a UTF-8 byte order mark if present.
	if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF")
		text.remove_prefix(3);

	Playlist playlist(std::move(name));
	std::string pending_title;

	std::size_t line_start = 0;
	while (line_start <= text.size()) {
		const std::size_t line_end = std::min(text.find('\n', line_start), text.size());
		const std::string line = trim(text.substr(line_start, line_end - line_start));
		line_start = line_end + 1;

		if (line.empty())
			continue;

		if (line.starts_with("#EXTINF:")) {
			const auto comma = line.find(',');
			pending_title = comma == std::string::npos ? std::string() : trim(line.substr(comma + 1));
			continue;
		}
		if (line.starts_with('#'))
			continue;

		// Absolute paths and URLs are kept exactly as written; only relative
		// file paths are resolved against the playlist's directory.
		std::string resolved = line;
		if (!base_directory.empty() && line.find("://") == std::string::npos) {
			try {
				const std::filesystem::path entry = utf8_path(line);
				if (entry.is_relative())
					resolved = path_to_utf8((base_directory / entry).lexically_normal());
			} catch (const std::exception &) {
				return parse_error("invalid path in M3U playlist");
			}
		}

		auto item = make_media_item(resolved);
		if (!item)
			return item.error();
		if (!pending_title.empty())
			item.value().title = pending_title;
		pending_title.clear();

		if (auto added = playlist.add(std::move(item).value()); !added)
			return added.error();
	}

	return playlist;
}

} // namespace playoutforge::core
