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

#include <playoutforge/core/playlist.hpp>
#include <playoutforge/core/result.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <string_view>
#include <vector>

namespace playoutforge::core {

// Boundary to whatever actually renders media (an OBS media source in the
// plugin, a fake in tests). Implementations report failures such as missing
// files through the returned Result instead of throwing.
class MediaPlayer {
public:
	virtual ~MediaPlayer() = default;
	virtual Result<void> play(const MediaItem &item) = 0;
	virtual void pause() = 0;
	virtual void resume() = 0;
	virtual void stop() = 0;
};

enum class PlaybackState { stopped, playing, paused };

std::string_view to_string(PlaybackState state) noexcept;

// Drives a MediaPlayer through a playlist: sequential or shuffled order,
// repeat modes, skipping of unplayable items, and live playlist edits that do
// not interrupt the item currently on air.
//
// Not thread-safe: call it from a single thread (the UI thread in the plugin).
class PlaybackController {
public:
	PlaybackController(MediaPlayer &player, std::uint32_t shuffle_seed = std::random_device{}());

	// Replaces the playlist. If an item is playing and still exists in the new
	// playlist, it keeps playing and the play order is rebuilt around it. If
	// it was removed, the current item finishes and playback continues with
	// what would have followed it.
	void set_playlist(Playlist playlist);
	[[nodiscard]] const Playlist &playlist() const noexcept { return playlist_; }

	void set_repeat_mode(RepeatMode mode);
	void set_shuffle(bool enabled);

	// While stopped, makes the item with this id the one play() starts with
	// (used to resume after a restart). Returns false if it does not exist.
	bool select(std::string_view item_id);

	// Starts playback at the current position (or the first item). Resumes if paused.
	Result<void> play();
	Result<void> play_at(std::size_t playlist_index);
	void pause();
	void stop();
	Result<void> next();
	Result<void> previous();

	// Called by the player integration when the current item finished playing.
	Result<void> on_media_ended();

	[[nodiscard]] PlaybackState state() const noexcept { return state_; }
	[[nodiscard]] std::optional<std::size_t> current_index() const noexcept;
	[[nodiscard]] const MediaItem *current_item() const noexcept;
	// Playlist index of the item that would play after the current one, if any.
	[[nodiscard]] std::optional<std::size_t> upcoming_index() const noexcept;

private:
	enum class Direction { forward, backward };

	void rebuild_order(std::optional<std::size_t> keep_first);
	std::optional<std::size_t> order_position_of(std::size_t playlist_index) const noexcept;
	std::optional<std::size_t> step(std::size_t position, Direction direction, bool wrap) const noexcept;
	// Plays the item at `position` in the play order; on failure tries the
	// following items, each at most once, before giving up.
	Result<void> start_from(std::size_t position, Direction direction, bool wrap);

	MediaPlayer &player_;
	std::mt19937 rng_;
	Playlist playlist_;
	std::vector<std::size_t> order_;
	// Position in order_ of the current item. Unset when nothing is selected
	// or when the item on air was removed from the playlist by a live edit.
	std::optional<std::size_t> position_;
	// After the item on air was removed: the order position to continue
	// from when it ends (unset means nothing followed it).
	std::optional<std::size_t> resume_position_;
	bool current_removed_ = false;
	// Copy of the item loaded in the player, kept even if it is removed from the playlist.
	std::optional<MediaItem> on_air_;
	PlaybackState state_ = PlaybackState::stopped;
};

} // namespace playoutforge::core
