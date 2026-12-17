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

#include <playoutforge/core/playback_controller.hpp>
#include <playoutforge/core/playlist_history.hpp>

#include <QObject>
#include <QString>

namespace playoutforge {

// The on-air playlist as edited from the dock and from the Manager. Every edit
// goes through commit(), so both views stay in step and share one undo history.
// Edits never interrupt the item on air.
class PlaylistDocument final : public QObject {
	Q_OBJECT

public:
	explicit PlaylistDocument(core::PlaybackController &controller, QObject *parent = nullptr);

	[[nodiscard]] const core::Playlist &playlist() const noexcept { return controller_.playlist(); }
	[[nodiscard]] const core::PlaybackController &controller() const noexcept { return controller_; }

	// Applies an edited copy of the playlist. `label` names the edit in the
	// Undo menu. Returns false when nothing changed.
	bool commit(core::Playlist playlist, const QString &label);

	[[nodiscard]] bool can_undo() const noexcept { return history_.can_undo(); }
	[[nodiscard]] bool can_redo() const noexcept { return history_.can_redo(); }
	[[nodiscard]] QString undo_label() const;
	[[nodiscard]] QString redo_label() const;
	void undo();
	void redo();

	// Tells the views that another item is on air or that playback started or stopped.
	void notify_playback() { emit playback_changed(); }

signals:
	void changed();
	void playback_changed();

private:
	core::PlaybackController &controller_;
	core::PlaylistHistory history_;
};

} // namespace playoutforge
