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

#include <playoutforge/core/playlist_history.hpp>

namespace playoutforge::core {

void PlaylistHistory::record(Playlist before, std::string label)
{
	redo_.clear();
	if (limit_ == 0)
		return;
	if (undo_.size() >= limit_)
		undo_.erase(undo_.begin());
	undo_.push_back({std::move(before), std::move(label)});
}

void PlaylistHistory::clear() noexcept
{
	undo_.clear();
	redo_.clear();
}

std::string PlaylistHistory::undo_label() const
{
	return undo_.empty() ? std::string() : undo_.back().label;
}

std::string PlaylistHistory::redo_label() const
{
	return redo_.empty() ? std::string() : redo_.back().label;
}

std::optional<Playlist> PlaylistHistory::step(std::vector<Entry> &from, std::vector<Entry> &to, const Playlist &current)
{
	if (from.empty())
		return std::nullopt;

	Entry entry = std::move(from.back());
	from.pop_back();
	to.push_back({current, entry.label});

	entry.playlist.set_repeat_mode(current.repeat_mode());
	entry.playlist.set_shuffle(current.shuffle());
	return std::move(entry.playlist);
}

std::optional<Playlist> PlaylistHistory::undo(const Playlist &current)
{
	return step(undo_, redo_, current);
}

std::optional<Playlist> PlaylistHistory::redo(const Playlist &current)
{
	return step(redo_, undo_, current);
}

} // namespace playoutforge::core
