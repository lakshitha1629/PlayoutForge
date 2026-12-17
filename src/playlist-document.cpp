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

#include "playlist-document.hpp"

#include "ui-helpers.hpp"

namespace playoutforge {

PlaylistDocument::PlaylistDocument(core::PlaybackController &controller, QObject *parent)
	: QObject(parent),
	  controller_(controller)
{
}

bool PlaylistDocument::commit(core::Playlist playlist, const QString &label)
{
	if (playlist == controller_.playlist())
		return false;
	history_.record(controller_.playlist(), ui::to_utf8(label));
	controller_.set_playlist(std::move(playlist));
	emit changed();
	return true;
}

QString PlaylistDocument::undo_label() const
{
	return ui::from_utf8(history_.undo_label());
}

QString PlaylistDocument::redo_label() const
{
	return ui::from_utf8(history_.redo_label());
}

void PlaylistDocument::undo()
{
	if (auto playlist = history_.undo(controller_.playlist())) {
		controller_.set_playlist(std::move(*playlist));
		emit changed();
	}
}

void PlaylistDocument::redo()
{
	if (auto playlist = history_.redo(controller_.playlist())) {
		controller_.set_playlist(std::move(*playlist));
		emit changed();
	}
}

} // namespace playoutforge
