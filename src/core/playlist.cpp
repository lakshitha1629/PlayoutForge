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

#include <array>
#include <filesystem>
#include <random>

namespace playoutforge::core {

std::string_view to_string(RepeatMode mode) noexcept
{
	switch (mode) {
	case RepeatMode::off:
		return "off";
	case RepeatMode::all:
		return "all";
	case RepeatMode::one:
		return "one";
	}
	return "off";
}

std::optional<RepeatMode> repeat_mode_from_string(std::string_view text) noexcept
{
	if (text == "off")
		return RepeatMode::off;
	if (text == "all")
		return RepeatMode::all;
	if (text == "one")
		return RepeatMode::one;
	return std::nullopt;
}

std::string generate_id()
{
	static constexpr std::array<char, 16> hex = {'0', '1', '2', '3', '4', '5', '6', '7',
						     '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'};
	thread_local std::mt19937_64 engine{std::random_device{}()};

	std::string id(16, '0');
	std::uint64_t value = engine();
	for (char &c : id) {
		c = hex[value & 0xF];
		value >>= 4;
	}
	return id;
}

Result<MediaItem> make_media_item(std::string_view utf8_path)
{
	if (utf8_path.empty())
		return make_error(ErrorCode::invalid_argument, "media path is empty");

	std::string title;
	try {
		const std::filesystem::path path(std::u8string(utf8_path.begin(), utf8_path.end()));
		const std::u8string stem = path.stem().u8string();
		title.assign(stem.begin(), stem.end());
	} catch (const std::exception &) {
		// Invalid UTF-8 cannot be converted to a native path; fall back to the raw text.
	}
	if (title.empty())
		title = std::string(utf8_path);

	MediaItem item;
	item.id = generate_id();
	item.path = std::string(utf8_path);
	item.title = std::move(title);
	return item;
}

Result<MediaItem> make_media_item(const MediaAsset &asset)
{
	auto item = make_media_item(std::string_view(asset.path));
	if (!item)
		return item;
	if (!asset.title.empty())
		item.value().title = asset.title;
	item.value().mark_in_ms = asset.mark_in_ms;
	item.value().mark_out_ms = asset.mark_out_ms;
	item.value().image_duration_ms = asset.image_duration_ms;
	return item;
}

bool plays_same_media(const MediaItem &a, const MediaItem &b) noexcept
{
	return a.path == b.path && a.mark_in_ms == b.mark_in_ms && a.mark_out_ms == b.mark_out_ms &&
	       a.image_duration_ms == b.image_duration_ms;
}

Playlist::Playlist(std::string name) : name_(std::move(name)) {}

Result<void> Playlist::validate_new_item(const MediaItem &item) const
{
	if (item.id.empty())
		return make_error(ErrorCode::invalid_argument, "media item id is empty");
	if (item.path.empty())
		return make_error(ErrorCode::invalid_argument, "media item path is empty");
	if (index_of(item.id))
		return make_error(ErrorCode::invalid_argument, "duplicate media item id: " + item.id);
	return {};
}

Result<void> Playlist::add(MediaItem item)
{
	return insert(items_.size(), std::move(item));
}

Result<void> Playlist::insert(std::size_t index, MediaItem item)
{
	if (index > items_.size())
		return make_error(ErrorCode::invalid_argument, "insert position is out of range");
	if (auto valid = validate_new_item(item); !valid)
		return valid;

	items_.insert(items_.begin() + static_cast<std::ptrdiff_t>(index), std::move(item));
	return {};
}

Result<void> Playlist::remove(std::size_t index)
{
	if (index >= items_.size())
		return make_error(ErrorCode::invalid_argument, "remove position is out of range");

	items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(index));
	return {};
}

Result<void> Playlist::update(MediaItem item)
{
	const auto index = index_of(item.id);
	if (!index)
		return make_error(ErrorCode::not_found, "media item is not in the playlist: " + item.id);
	if (item.path.empty())
		return make_error(ErrorCode::invalid_argument, "media item path is empty");
	items_[*index] = std::move(item);
	return {};
}

Result<void> Playlist::move(std::size_t from, std::size_t to)
{
	if (from >= items_.size() || to >= items_.size())
		return make_error(ErrorCode::invalid_argument, "move position is out of range");
	if (from == to)
		return {};

	MediaItem item = std::move(items_[from]);
	items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(from));
	items_.insert(items_.begin() + static_cast<std::ptrdiff_t>(to), std::move(item));
	return {};
}

std::optional<std::size_t> Playlist::index_of(std::string_view item_id) const noexcept
{
	for (std::size_t i = 0; i < items_.size(); ++i) {
		if (items_[i].id == item_id)
			return i;
	}
	return std::nullopt;
}

} // namespace playoutforge::core
