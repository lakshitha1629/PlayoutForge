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
#include <playoutforge/core/playlist.hpp>

#include <QAbstractTableModel>
#include <QWidget>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

class QAction;
class QLineEdit;
class QSettings;
class QSplitter;
class QTableView;
class QTimer;
class QToolBar;

namespace playoutforge {

class MediaFilterProxy;
class MediaLibraryModel;
class PlaylistDocument;

// Table view of the playlist. Rows are dragged to reorder them; files and
// library items can be dropped between rows.
class PlaylistTableModel final : public QAbstractTableModel {
	Q_OBJECT

public:
	enum Column { number, title, status, start, play_length, trim, type, column_count };
	enum class Playback { none, on_air, paused, next };

	struct Row {
		core::MediaItem item;
		core::MediaAsset media;               // file details, with the marks of this item
		std::optional<std::int64_t> start_ms; // offset from the start of the playlist
		Playback playback = Playback::none;
	};

	using QAbstractTableModel::QAbstractTableModel;

	int rowCount(const QModelIndex &parent = {}) const override;
	int columnCount(const QModelIndex &parent = {}) const override;
	QVariant data(const QModelIndex &index, int role) const override;
	QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
	Qt::ItemFlags flags(const QModelIndex &index) const override;
	Qt::DropActions supportedDropActions() const override;
	Qt::DropActions supportedDragActions() const override;
	QStringList mimeTypes() const override;
	QMimeData *mimeData(const QModelIndexList &indexes) const override;
	bool dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
			  const QModelIndex &parent) override;

	// Returns true when the rows were replaced, which clears the selection of
	// attached views; otherwise they were only updated in place.
	bool set_rows(std::vector<Row> rows);
	[[nodiscard]] const std::vector<Row> &rows() const noexcept { return rows_; }

signals:
	void items_dropped(const std::vector<std::string> &ids, int row);
	void files_dropped(const QStringList &files, int row);

private:
	std::vector<Row> rows_;
};

// Playlist page of the Manager: the media library on the left and the playlist
// beside it. The Manager shows the preview and the properties of the selected
// item as the third panel.
//
// Nothing here starts playout. Edits go through the PlaylistDocument and can be
// undone.
class PlaylistEditor final : public QWidget {
	Q_OBJECT

public:
	// Looks up the file details for a playlist item.
	using Describe = std::function<core::MediaAsset(const core::MediaItem &item)>;

	PlaylistEditor(PlaylistDocument &document, const core::MediaLibrary &library, MediaLibraryModel &library_model,
		       Describe describe, QWidget *parent = nullptr);

	void set_actions(QAction *add, const QList<QAction *> &toolbar_actions);

	// Reloads the rows shortly; repeated calls are combined.
	void schedule_refresh();
	void refresh();

	[[nodiscard]] std::vector<std::string> selected_ids() const;
	[[nodiscard]] std::vector<std::string> selected_media_ids() const;
	[[nodiscard]] const core::MediaItem *find_item(const std::string &id) const;
	void select_items(const std::vector<std::string> &ids);
	void select_relative(int offset);
	void select_all();

	// Adds library assets; returns how many were added. `row` = -1 appends.
	int add_assets(const std::vector<std::string> &asset_ids, int row = -1);
	void remove_selected();
	void duplicate_selected();
	void move_selected(int offset);
	[[nodiscard]] bool can_move(int offset) const;
	void update_item(core::MediaItem item, const QString &label);

	// For example "4 items · 12:30 · 1 selected".
	[[nodiscard]] QString summary() const;

	void save_layout(QSettings &settings) const;
	void restore_layout(const QSettings &settings);
	void reset_layout();

signals:
	// Playlist rows were selected or deselected.
	void selection_changed();
	void media_selection_changed();
	void refreshed();
	// A library item was selected in the left panel.
	void media_selected(const std::string &asset_id);
	void preview_requested();
	void context_menu_requested(const QPoint &global_position);
	void message(const QString &text, bool error);

private:
	void insert_items(std::vector<core::MediaItem> items, int row);
	void move_items(const std::vector<std::string> &ids, int row);
	void add_files(const QStringList &files, int row);
	[[nodiscard]] std::vector<int> selected_rows() const;

	PlaylistDocument &document_;
	const core::MediaLibrary &library_;
	Describe describe_;
	PlaylistTableModel *model_ = nullptr;
	MediaFilterProxy *media_proxy_ = nullptr;
	QTimer *refresh_timer_ = nullptr;
	QSplitter *splitter_ = nullptr;
	QLineEdit *search_edit_ = nullptr;
	QTableView *media_view_ = nullptr;
	QTableView *table_ = nullptr;
	QToolBar *toolbar_ = nullptr;
	QWidget *media_panel_ = nullptr;
};

} // namespace playoutforge
