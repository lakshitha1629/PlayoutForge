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

#include <playoutforge/core/media_library.hpp>
#include <playoutforge/core/result.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace playoutforge::core {

// A single playable entry. Paths are stored as UTF-8 so playlists survive
// round trips through JSON on every platform.
struct MediaItem {
	std::string id;
	std::string path;
	std::string title;
	// Part of the file that plays. An unset Mark Out means "until the end".
	std::int64_t mark_in_ms = 0;
	std::optional<std::int64_t> mark_out_ms;
	// How long an image stays on air. Ignored for video and audio.
	std::int64_t image_duration_ms = default_image_duration_ms;

	friend bool operator==(const MediaItem &, const MediaItem &) = default;
};

enum class RepeatMode { off, all, one };

std::string_view to_string(RepeatMode mode) noexcept;
std::optional<RepeatMode> repeat_mode_from_string(std::string_view text) noexcept;

// Returns a random identifier suitable for media items and playlists.
std::string generate_id();

// Builds a media item for a file path, using the file name without its
// extension as the title.
Result<MediaItem> make_media_item(std::string_view utf8_path);
// Builds a media item from a library asset, keeping its title, marks and image
// duration. The item is independent: later library changes do not affect it.
Result<MediaItem> make_media_item(const MediaAsset &asset);

// True when playing either item gives the same result, whatever their ids and
// titles are.
[[nodiscard]] bool plays_same_media(const MediaItem &a, const MediaItem &b) noexcept;

class Playlist {
public:
	Playlist() = default;
	explicit Playlist(std::string name);

	[[nodiscard]] const std::string &id() const noexcept { return id_; }
	[[nodiscard]] const std::string &name() const noexcept { return name_; }
	[[nodiscard]] RepeatMode repeat_mode() const noexcept { return repeat_mode_; }
	[[nodiscard]] bool shuffle() const noexcept { return shuffle_; }
	[[nodiscard]] const std::vector<MediaItem> &items() const noexcept { return items_; }
	[[nodiscard]] std::size_t size() const noexcept { return items_.size(); }
	[[nodiscard]] bool empty() const noexcept { return items_.empty(); }

	void set_id(std::string id) { id_ = std::move(id); }
	void set_name(std::string name) { name_ = std::move(name); }
	void set_repeat_mode(RepeatMode mode) noexcept { repeat_mode_ = mode; }
	void set_shuffle(bool enabled) noexcept { shuffle_ = enabled; }

	// Rejects items with an empty id or path, and duplicate ids.
	Result<void> add(MediaItem item);
	Result<void> insert(std::size_t index, MediaItem item);
	Result<void> remove(std::size_t index);
	// Replaces the item that has the same id.
	Result<void> update(MediaItem item);
	// Moves the item at `from` so that it ends up at position `to`.
	Result<void> move(std::size_t from, std::size_t to);
	void clear() noexcept { items_.clear(); }

	[[nodiscard]] std::optional<std::size_t> index_of(std::string_view item_id) const noexcept;

	friend bool operator==(const Playlist &, const Playlist &) = default;

private:
	Result<void> validate_new_item(const MediaItem &item) const;

	std::string id_ = generate_id();
	std::string name_ = "Playlist";
	RepeatMode repeat_mode_ = RepeatMode::off;
	bool shuffle_ = false;
	std::vector<MediaItem> items_;
};

} // namespace playoutforge::core
