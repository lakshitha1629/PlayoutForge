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

#include <QListWidget>
#include <QString>
#include <QStringList>

#include <string>
#include <vector>

namespace playoutforge {

// Playlist list widget: drag to reorder, drop files from Explorer to add
// them at the drop position, Delete to remove, Enter to play, and a hint
// when the playlist is empty. Each row stores its media item id in
// Qt::UserRole.
class PlaylistView final : public QListWidget {
	Q_OBJECT

public:
	explicit PlaylistView(QWidget *parent = nullptr);

	void set_empty_hint(const QString &hint);
	// Item ids in the order currently shown.
	[[nodiscard]] std::vector<std::string> item_ids() const;
	[[nodiscard]] std::vector<int> selected_rows() const;

signals:
	// Local files dropped from outside; `row` is the insertion index (-1 = end).
	void files_dropped(const QStringList &paths, int row);
	// The user reordered rows by dragging.
	void order_changed();
	void delete_requested();
	void play_requested(int row);

protected:
	void dragEnterEvent(QDragEnterEvent *event) override;
	void dragMoveEvent(QDragMoveEvent *event) override;
	void dropEvent(QDropEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	void paintEvent(QPaintEvent *event) override;

private:
	QString empty_hint_;
};

} // namespace playoutforge
