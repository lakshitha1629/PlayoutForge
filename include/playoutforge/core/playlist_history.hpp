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

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace playoutforge::core {

// Undo and redo for playlist edits. Each entry keeps the playlist as it was
// before one edit. Repeat and shuffle are playback settings rather than edits,
// so undo and redo leave them as they currently are.
class PlaylistHistory {
public:
	explicit PlaylistHistory(std::size_t limit = 100) : limit_(limit) {}

	// Call with the playlist as it was before an edit. Drops the redo entries.
	void record(Playlist before, std::string label);
	void clear() noexcept;

	[[nodiscard]] bool can_undo() const noexcept { return !undo_.empty(); }
	[[nodiscard]] bool can_redo() const noexcept { return !redo_.empty(); }
	// Label of the edit that would be undone or redone; empty if there is none.
	[[nodiscard]] std::string undo_label() const;
	[[nodiscard]] std::string redo_label() const;

	// Return the playlist to switch to, given the one in use now.
	std::optional<Playlist> undo(const Playlist &current);
	std::optional<Playlist> redo(const Playlist &current);

private:
	struct Entry {
		Playlist playlist;
		std::string label;
	};

	static std::optional<Playlist> step(std::vector<Entry> &from, std::vector<Entry> &to, const Playlist &current);

	std::size_t limit_;
	std::vector<Entry> undo_;
	std::vector<Entry> redo_;
};

} // namespace playoutforge::core
