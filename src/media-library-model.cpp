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

#include "media-library-model.hpp"

#include "ui-helpers.hpp"

#include <QApplication>
#include <QColor>
#include <QDateTime>
#include <QFileInfo>
#include <QLocale>
#include <QMimeData>
#include <QPixmap>
#include <QStyle>
#include <QUrl>

namespace playoutforge {

QString kind_text(core::MediaKind kind)
{
	switch (kind) {
	case core::MediaKind::video:
		return ui::text("PlayoutForge.Media.Kind.Video");
	case core::MediaKind::audio:
		return ui::text("PlayoutForge.Media.Kind.Audio");
	case core::MediaKind::image:
		return ui::text("PlayoutForge.Media.Kind.Image");
	case core::MediaKind::unknown:
		break;
	}
	return ui::text("PlayoutForge.Media.Kind.Unknown");
}

QString status_text(core::MediaStatus status)
{
	switch (status) {
	case core::MediaStatus::pending:
		return ui::text("PlayoutForge.Media.Status.Pending");
	case core::MediaStatus::ok:
		return ui::text("PlayoutForge.Media.Status.Ok");
	case core::MediaStatus::warning:
		return ui::text("PlayoutForge.Media.Status.Warning");
	case core::MediaStatus::missing:
		return ui::text("PlayoutForge.Media.Status.Missing");
	case core::MediaStatus::unreadable:
		return ui::text("PlayoutForge.Media.Status.Unreadable");
	}
	return {};
}

QString format_duration(std::int64_t ms)
{
	if (ms <= 0)
		return QString::fromUtf8("—");
	const std::int64_t total = ms / 1000;
	const std::int64_t hours = total / 3600;
	const std::int64_t minutes = (total / 60) % 60;
	const std::int64_t seconds = total % 60;
	const std::int64_t tenths = (ms % 1000) / 100;
	if (hours > 0)
		return QString("%1:%2:%3.%4")
			.arg(hours)
			.arg(minutes, 2, 10, QChar('0'))
			.arg(seconds, 2, 10, QChar('0'))
			.arg(tenths);
	return QString("%1:%2.%3").arg(minutes).arg(seconds, 2, 10, QChar('0')).arg(tenths);
}

QString format_size(std::int64_t bytes)
{
	return bytes > 0 ? QLocale().formattedDataSize(bytes) : QString::fromUtf8("—");
}

MediaLibraryModel::MediaLibraryModel(const core::MediaLibrary &library,
				     std::function<QString(const std::string &)> thumbnail_file, QObject *parent)
	: QAbstractTableModel(parent),
	  library_(library),
	  thumbnail_file_(std::move(thumbnail_file))
{
}

int MediaLibraryModel::rowCount(const QModelIndex &parent) const
{
	return parent.isValid() ? 0 : static_cast<int>(library_.size());
}

int MediaLibraryModel::columnCount(const QModelIndex &parent) const
{
	return parent.isValid() ? 0 : column_count;
}

const core::MediaAsset *MediaLibraryModel::asset_at(int row) const
{
	if (row < 0 || row >= static_cast<int>(library_.size()))
		return nullptr;
	return &library_.assets()[static_cast<std::size_t>(row)];
}

int MediaLibraryModel::row_of(const std::string &id) const
{
	const auto &assets = library_.assets();
	for (std::size_t i = 0; i < assets.size(); ++i) {
		if (assets[i].id == id)
			return static_cast<int>(i);
	}
	return -1;
}

QIcon MediaLibraryModel::icon_for(const core::MediaAsset &asset) const
{
	const QString key = ui::from_utf8(asset.id);
	if (auto it = thumbnails_.constFind(key); it != thumbnails_.constEnd())
		return *it;

	QIcon icon;
	const QString file = thumbnail_file_(asset.id);
	if (QFileInfo::exists(file))
		icon = QIcon(QPixmap(file));
	if (icon.isNull()) {
		QStyle *style = QApplication::style();
		if (asset.status == core::MediaStatus::missing || asset.status == core::MediaStatus::unreadable)
			icon = style->standardIcon(QStyle::SP_MessageBoxWarning);
		else if (asset.kind == core::MediaKind::audio)
			icon = style->standardIcon(QStyle::SP_MediaVolume);
		else
			icon = style->standardIcon(QStyle::SP_FileIcon);
	}
	thumbnails_.insert(key, icon);
	return icon;
}

QVariant MediaLibraryModel::data(const QModelIndex &index, int role) const
{
	const core::MediaAsset *asset = index.isValid() ? asset_at(index.row()) : nullptr;
	if (!asset)
		return {};

	const bool trimmed = asset->mark_in_ms > 0 || asset->mark_out_ms.has_value();
	const bool problem = asset->status == core::MediaStatus::missing ||
			     asset->status == core::MediaStatus::unreadable ||
			     asset->status == core::MediaStatus::warning;

	if (role == id_role)
		return ui::from_utf8(asset->id);

	if (role == Qt::DecorationRole && index.column() == name)
		return icon_for(*asset);

	if (role == Qt::ForegroundRole && index.column() == status && problem)
		return QColor(asset->status == core::MediaStatus::warning ? ui::colour_warning : ui::colour_error);

	if (role == Qt::ToolTipRole) {
		QString tip = ui::from_utf8(asset->path);
		if (!asset->status_detail.empty())
			tip += "\n" + ui::from_utf8(asset->status_detail);
		if (is_duplicate(asset->id))
			tip += "\n" + ui::text("PlayoutForge.Media.DuplicateTip");
		return tip;
	}

	if (role == Qt::TextAlignmentRole) {
		switch (index.column()) {
		case duration:
		case play_length:
		case size:
			return QVariant(Qt::AlignRight | Qt::AlignVCenter);
		default:
			return {};
		}
	}

	if (role == sort_role) {
		switch (index.column()) {
		case duration:
			return QVariant::fromValue<qlonglong>(asset->metadata.duration_ms);
		case play_length:
			return QVariant::fromValue<qlonglong>(core::effective_duration_ms(*asset));
		case resolution:
			return QVariant::fromValue<qlonglong>(static_cast<qlonglong>(asset->metadata.width) *
							      asset->metadata.height);
		case size:
			return QVariant::fromValue<qlonglong>(asset->metadata.file_size);
		case status:
			return static_cast<int>(asset->status);
		default:
			return data(index, Qt::DisplayRole).toString().toLower();
		}
	}

	if (role != Qt::DisplayRole)
		return {};

	switch (index.column()) {
	case name:
		return ui::from_utf8(asset->title);
	case type:
		return kind_text(asset->kind);
	case duration:
		return asset->kind == core::MediaKind::image ? QString::fromUtf8("—")
							     : format_duration(asset->metadata.duration_ms);
	case play_length:
		return format_duration(core::effective_duration_ms(*asset)) +
		       (trimmed ? QString::fromUtf8(" ✂") : QString());
	case resolution:
		return asset->metadata.width > 0
			       ? QString("%1×%2").arg(asset->metadata.width).arg(asset->metadata.height)
			       : QString::fromUtf8("—");
	case status: {
		QString text = status_text(asset->status);
		if (is_duplicate(asset->id))
			text += ", " + ui::text("PlayoutForge.Media.Status.Duplicate");
		return text;
	}
	case category:
		return ui::from_utf8(asset->category);
	case size:
		return format_size(asset->metadata.file_size);
	case path:
		return ui::from_utf8(asset->path);
	default:
		return {};
	}
}

QVariant MediaLibraryModel::headerData(int section, Qt::Orientation orientation, int role) const
{
	if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
		return {};
	static const char *keys[] = {
		"PlayoutForge.Media.Column.Name",       "PlayoutForge.Media.Column.Type",
		"PlayoutForge.Media.Column.Duration",   "PlayoutForge.Media.Column.PlayLength",
		"PlayoutForge.Media.Column.Resolution", "PlayoutForge.Media.Column.Status",
		"PlayoutForge.Media.Column.Category",   "PlayoutForge.Media.Column.Size",
		"PlayoutForge.Media.Column.Path",
	};
	return section >= 0 && section < column_count ? ui::text(keys[section]) : QVariant();
}

Qt::ItemFlags MediaLibraryModel::flags(const QModelIndex &index) const
{
	if (!index.isValid())
		return Qt::NoItemFlags;
	return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
}

QStringList MediaLibraryModel::mimeTypes() const
{
	return {"text/uri-list"};
}

// Dragging library items out (for example onto the playlist) carries file URLs.
QMimeData *MediaLibraryModel::mimeData(const QModelIndexList &indexes) const
{
	QList<QUrl> urls;
	std::set<int> rows;
	for (const QModelIndex &index : indexes)
		rows.insert(index.row());
	for (int row : rows) {
		if (const core::MediaAsset *asset = asset_at(row))
			urls.push_back(QUrl::fromLocalFile(ui::from_utf8(asset->path)));
	}
	auto *mime = new QMimeData();
	mime->setUrls(urls);
	return mime;
}

void MediaLibraryModel::refresh()
{
	beginResetModel();
	thumbnails_.clear();
	endResetModel();
}

void MediaLibraryModel::begin_append(int count)
{
	const int first = rowCount();
	beginInsertRows({}, first, first + count - 1);
}

void MediaLibraryModel::end_append()
{
	endInsertRows();
}

void MediaLibraryModel::asset_changed(const std::string &id, bool thumbnail_changed)
{
	if (thumbnail_changed)
		thumbnails_.remove(ui::from_utf8(id));
	const int row = row_of(id);
	if (row >= 0)
		emit dataChanged(index(row, 0), index(row, column_count - 1));
}

void MediaLibraryModel::set_duplicates(std::set<std::string> ids)
{
	if (ids == duplicates_)
		return;
	duplicates_ = std::move(ids);
	if (rowCount() > 0)
		emit dataChanged(index(0, status), index(rowCount() - 1, status));
}

MediaFilterProxy::MediaFilterProxy(QObject *parent) : QSortFilterProxyModel(parent)
{
	setSortRole(MediaLibraryModel::sort_role);
	setDynamicSortFilter(true);
}

void MediaFilterProxy::set_filter(core::LibraryFilter filter, bool duplicates_only)
{
	if (filter == filter_ && duplicates_only == duplicates_only_)
		return;
	filter_ = std::move(filter);
	duplicates_only_ = duplicates_only;
	invalidateFilter();
}

bool MediaFilterProxy::filterAcceptsRow(int source_row, const QModelIndex &) const
{
	const auto *model = static_cast<const MediaLibraryModel *>(sourceModel());
	const core::MediaAsset *asset = model ? model->asset_at(source_row) : nullptr;
	if (!asset)
		return false;
	if (duplicates_only_ && !model->is_duplicate(asset->id))
		return false;
	return core::matches(*asset, filter_);
}

} // namespace playoutforge
