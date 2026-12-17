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

#include <QAbstractTableModel>
#include <QHash>
#include <QIcon>
#include <QSortFilterProxyModel>

#include <functional>
#include <set>
#include <string>

namespace playoutforge {

// Table view of the media library. The library itself is owned elsewhere;
// call refresh() or asset_changed() after modifying it.
class MediaLibraryModel final : public QAbstractTableModel {
	Q_OBJECT

public:
	enum Column { name, type, duration, play_length, resolution, status, category, size, path, column_count };
	static constexpr int sort_role = Qt::UserRole + 1;
	static constexpr int id_role = Qt::UserRole + 2;

	MediaLibraryModel(const core::MediaLibrary &library, std::function<QString(const std::string &)> thumbnail_file,
			  QObject *parent = nullptr);

	int rowCount(const QModelIndex &parent = {}) const override;
	int columnCount(const QModelIndex &parent = {}) const override;
	QVariant data(const QModelIndex &index, int role) const override;
	QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
	Qt::ItemFlags flags(const QModelIndex &index) const override;
	QStringList mimeTypes() const override;
	QMimeData *mimeData(const QModelIndexList &indexes) const override;

	void refresh();
	// Bracket appending `count` assets to the end of the library.
	void begin_append(int count);
	void end_append();
	void asset_changed(const std::string &id, bool thumbnail_changed = false);
	void set_duplicates(std::set<std::string> ids);
	[[nodiscard]] bool is_duplicate(const std::string &id) const { return duplicates_.count(id) > 0; }
	[[nodiscard]] int row_of(const std::string &id) const;
	[[nodiscard]] const core::MediaAsset *asset_at(int row) const;

private:
	QIcon icon_for(const core::MediaAsset &asset) const;

	const core::MediaLibrary &library_;
	std::function<QString(const std::string &)> thumbnail_file_;
	mutable QHash<QString, QIcon> thumbnails_;
	std::set<std::string> duplicates_;
};

class MediaFilterProxy final : public QSortFilterProxyModel {
	Q_OBJECT

public:
	explicit MediaFilterProxy(QObject *parent = nullptr);

	void set_filter(core::LibraryFilter filter, bool duplicates_only);

protected:
	bool filterAcceptsRow(int source_row, const QModelIndex &source_parent) const override;

private:
	core::LibraryFilter filter_;
	bool duplicates_only_ = false;
};

QString kind_text(core::MediaKind kind);
QString status_text(core::MediaStatus status);
QString format_duration(std::int64_t ms);
QString format_size(std::int64_t bytes);

} // namespace playoutforge
