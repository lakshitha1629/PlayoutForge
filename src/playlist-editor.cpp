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

#include "playlist-editor.hpp"

#include "media-library-model.hpp"
#include "playlist-document.hpp"
#include "ui-helpers.hpp"

#include <QAction>
#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLineEdit>
#include <QMimeData>
#include <QPainter>
#include <QSettings>
#include <QSplitter>
#include <QTableView>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <set>

namespace playoutforge {

namespace {

constexpr const char *items_mime_type = "application/x-playoutforge-playlist-items";
constexpr int refresh_delay_ms = 50;

bool is_unavailable(const core::MediaAsset &media)
{
	return media.status == core::MediaStatus::missing || media.status == core::MediaStatus::unreadable;
}

// Table that explains itself while it is empty.
class HintTableView final : public QTableView {
public:
	using QTableView::QTableView;
	QString hint;

protected:
	void paintEvent(QPaintEvent *event) override
	{
		QTableView::paintEvent(event);
		if (!model() || model()->rowCount() > 0 || hint.isEmpty())
			return;
		QPainter painter(viewport());
		painter.setPen(QColor(ui::colour_muted));
		painter.drawText(viewport()->rect().adjusted(24, 24, -24, -24), Qt::AlignCenter | Qt::TextWordWrap,
				 hint);
	}
};

void set_up_table(QTableView *view)
{
	view->setSelectionBehavior(QAbstractItemView::SelectRows);
	view->setSelectionMode(QAbstractItemView::ExtendedSelection);
	view->setAlternatingRowColors(true);
	view->setWordWrap(false);
	view->verticalHeader()->hide();
	view->verticalHeader()->setDefaultSectionSize(26);
	view->horizontalHeader()->setHighlightSections(false);
}

} // namespace

// ---------------------------------------------------------------------------
// PlaylistTableModel

int PlaylistTableModel::rowCount(const QModelIndex &parent) const
{
	return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

int PlaylistTableModel::columnCount(const QModelIndex &parent) const
{
	return parent.isValid() ? 0 : column_count;
}

QVariant PlaylistTableModel::data(const QModelIndex &index, int role) const
{
	if (!index.isValid() || index.row() >= rowCount())
		return {};
	const Row &row = rows_[static_cast<std::size_t>(index.row())];
	const bool on_air = row.playback == Playback::on_air || row.playback == Playback::paused;

	switch (role) {
	case Qt::ToolTipRole:
		return ui::from_utf8(row.item.path);
	case Qt::FontRole:
		if (on_air) {
			QFont font;
			font.setBold(true);
			return font;
		}
		return {};
	case Qt::ForegroundRole:
		if (index.column() != status)
			return {};
		if (on_air)
			return QColor(ui::colour_success);
		if (is_unavailable(row.media))
			return QColor(ui::colour_error);
		if (row.media.status == core::MediaStatus::warning)
			return QColor(ui::colour_warning);
		return {};
	case Qt::TextAlignmentRole:
		if (index.column() == number || index.column() == start || index.column() == play_length)
			return QVariant(Qt::AlignRight | Qt::AlignVCenter);
		return {};
	case Qt::DisplayRole:
		break;
	default:
		return {};
	}

	const QString none = QString::fromUtf8("—");
	switch (index.column()) {
	case number:
		return index.row() + 1;
	case title:
		return ui::from_utf8(row.item.title);
	case start:
		return row.start_ms ? ui::format_time(*row.start_ms) : none;
	case play_length: {
		const std::int64_t length = core::effective_duration_ms(row.media);
		return length > 0 ? format_duration(length) : none;
	}
	case trim:
		if (row.media.kind == core::MediaKind::image)
			return none;
		if (row.item.mark_in_ms <= 0 && !row.item.mark_out_ms)
			return ui::text("PlayoutForge.Playlist.Trim.None");
		return QString::fromUtf8("%1 – %2").arg(row.item.mark_in_ms > 0 ? format_duration(row.item.mark_in_ms)
										: QString("0:00.0"),
							row.item.mark_out_ms ? format_duration(*row.item.mark_out_ms)
									     : ui::text("PlayoutForge.Preview.End"));
	case type:
		return row.media.kind == core::MediaKind::unknown ? none : kind_text(row.media.kind);
	case status:
		if (row.playback == Playback::on_air)
			return ui::text("PlayoutForge.Playlist.Status.OnAir");
		if (row.playback == Playback::paused)
			return ui::text("PlayoutForge.Playlist.Status.Paused");
		if (row.playback == Playback::next && !is_unavailable(row.media))
			return ui::text("PlayoutForge.Playlist.Status.Next");
		return status_text(row.media.status);
	default:
		return {};
	}
}

QVariant PlaylistTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
	if (orientation != Qt::Horizontal || section < 0 || section >= column_count)
		return {};
	if (role == Qt::ToolTipRole && section == start)
		return ui::text("PlayoutForge.Playlist.Column.Start.Tip");
	if (role != Qt::DisplayRole)
		return {};
	static const char *keys[] = {
		"PlayoutForge.Playlist.Column.Number",  "PlayoutForge.Media.Column.Name",
		"PlayoutForge.Media.Column.Status",     "PlayoutForge.Playlist.Column.Start",
		"PlayoutForge.Media.Column.PlayLength", "PlayoutForge.Playlist.Column.Trim",
		"PlayoutForge.Media.Column.Type",
	};
	return ui::text(keys[section]);
}

Qt::ItemFlags PlaylistTableModel::flags(const QModelIndex &index) const
{
	// Drops are accepted between rows only, never onto a row.
	if (!index.isValid())
		return Qt::ItemIsDropEnabled;
	return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
}

Qt::DropActions PlaylistTableModel::supportedDropActions() const
{
	return Qt::MoveAction | Qt::CopyAction;
}

Qt::DropActions PlaylistTableModel::supportedDragActions() const
{
	return Qt::MoveAction;
}

QStringList PlaylistTableModel::mimeTypes() const
{
	return {items_mime_type, "text/uri-list"};
}

QMimeData *PlaylistTableModel::mimeData(const QModelIndexList &indexes) const
{
	std::set<int> dragged;
	for (const QModelIndex &index : indexes)
		dragged.insert(index.row());
	QStringList ids;
	for (int row : dragged)
		ids << ui::from_utf8(rows_[static_cast<std::size_t>(row)].item.id);
	auto *mime = new QMimeData();
	mime->setData(items_mime_type, ids.join('\n').toUtf8());
	return mime;
}

bool PlaylistTableModel::dropMimeData(const QMimeData *data, Qt::DropAction, int row, int, const QModelIndex &)
{
	const int target = row < 0 ? rowCount() : row;
	if (data->hasFormat(items_mime_type)) {
		std::vector<std::string> ids;
		for (const QString &id : QString::fromUtf8(data->data(items_mime_type)).split('\n', Qt::SkipEmptyParts))
			ids.push_back(ui::to_utf8(id));
		emit items_dropped(ids, target);
		return true;
	}
	QStringList files;
	for (const QUrl &url : data->urls()) {
		if (url.isLocalFile())
			files << url.toLocalFile();
	}
	if (files.isEmpty())
		return false;
	emit files_dropped(files, target);
	return true;
}

bool PlaylistTableModel::set_rows(std::vector<Row> rows)
{
	const bool same_items = std::equal(rows.begin(), rows.end(), rows_.begin(), rows_.end(),
					   [](const Row &a, const Row &b) { return a.item.id == b.item.id; });
	if (!same_items) {
		beginResetModel();
		rows_ = std::move(rows);
		endResetModel();
		return true;
	}
	rows_ = std::move(rows);
	if (!rows_.empty())
		emit dataChanged(index(0, 0), index(rowCount() - 1, column_count - 1));
	return false;
}

// ---------------------------------------------------------------------------
// PlaylistEditor

PlaylistEditor::PlaylistEditor(PlaylistDocument &document, const core::MediaLibrary &library,
			       MediaLibraryModel &library_model, Describe describe, QWidget *parent)
	: QWidget(parent),
	  document_(document),
	  library_(library),
	  describe_(std::move(describe))
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	splitter_ = new QSplitter(Qt::Horizontal, this);
	splitter_->setChildrenCollapsible(false);
	layout->addWidget(splitter_);

	media_panel_ = new QWidget(splitter_);
	auto *media_layout = new QVBoxLayout(media_panel_);
	media_layout->setContentsMargins(4, 4, 4, 4);
	media_layout->setSpacing(4);
	search_edit_ = new QLineEdit(media_panel_);
	search_edit_->setPlaceholderText(ui::text("PlayoutForge.Manager.Search"));
	search_edit_->setAccessibleName(ui::text("PlayoutForge.Manager.Search"));
	search_edit_->setClearButtonEnabled(true);
	media_layout->addWidget(search_edit_);

	media_proxy_ = new MediaFilterProxy(this);
	media_proxy_->setSourceModel(&library_model);
	auto *media_view = new HintTableView(media_panel_);
	media_view->hint = ui::text("PlayoutForge.Playlist.NoMedia");
	media_view_ = media_view;
	media_view_->setModel(media_proxy_);
	set_up_table(media_view_);
	media_view_->setSortingEnabled(true);
	media_view_->sortByColumn(MediaLibraryModel::name, Qt::AscendingOrder);
	media_view_->setIconSize(QSize(40, 22));
	media_view_->setDragEnabled(true);
	media_view_->setDragDropMode(QAbstractItemView::DragOnly);
	media_view_->setAccessibleName(ui::text("PlayoutForge.Manager.Nav.MediaLibrary"));
	for (int column = 0; column < MediaLibraryModel::column_count; ++column)
		media_view_->setColumnHidden(column, column != MediaLibraryModel::name &&
							     column != MediaLibraryModel::play_length);
	media_view_->horizontalHeader()->setSectionResizeMode(MediaLibraryModel::name, QHeaderView::Stretch);
	media_layout->addWidget(media_view_, 1);
	splitter_->addWidget(media_panel_);

	auto *playlist_panel = new QWidget(splitter_);
	auto *playlist_layout = new QVBoxLayout(playlist_panel);
	playlist_layout->setContentsMargins(4, 4, 4, 4);
	playlist_layout->setSpacing(4);
	toolbar_ = new QToolBar(playlist_panel);
	// Actions without an icon still show their text.
	toolbar_->setToolButtonStyle(Qt::ToolButtonIconOnly);
	playlist_layout->addWidget(toolbar_);

	model_ = new PlaylistTableModel(this);
	auto *table = new HintTableView(playlist_panel);
	table->hint = ui::text("PlayoutForge.Playlist.Empty");
	table_ = table;
	table_->setModel(model_);
	set_up_table(table_);
	table_->setDragEnabled(true);
	table_->setAcceptDrops(true);
	table_->setDragDropMode(QAbstractItemView::DragDrop);
	table_->setDefaultDropAction(Qt::MoveAction);
	table_->setDragDropOverwriteMode(false);
	table_->setDropIndicatorShown(true);
	table_->setContextMenuPolicy(Qt::CustomContextMenu);
	table_->horizontalHeader()->setStretchLastSection(true);
	table_->setAccessibleName(ui::text("PlayoutForge.Manager.Nav.Playlist"));
	playlist_layout->addWidget(table_, 1);
	splitter_->addWidget(playlist_panel);
	splitter_->setStretchFactor(1, 1);
	reset_layout();

	refresh_timer_ = new QTimer(this);
	refresh_timer_->setSingleShot(true);
	refresh_timer_->setInterval(refresh_delay_ms);
	connect(refresh_timer_, &QTimer::timeout, this, &PlaylistEditor::refresh);

	connect(search_edit_, &QLineEdit::textChanged, this, [this](const QString &text) {
		core::LibraryFilter filter;
		filter.text = ui::to_utf8(text.trimmed());
		media_proxy_->set_filter(std::move(filter), false);
	});
	connect(media_view_->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
		const auto ids = selected_media_ids();
		if (ids.size() == 1)
			emit media_selected(ids.front());
		emit media_selection_changed();
	});
	connect(media_view_, &QAbstractItemView::doubleClicked, this, &PlaylistEditor::preview_requested);
	connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this,
		&PlaylistEditor::selection_changed);
	connect(table_, &QAbstractItemView::doubleClicked, this, &PlaylistEditor::preview_requested);
	connect(table_, &QWidget::customContextMenuRequested, this, [this](const QPoint &position) {
		emit context_menu_requested(table_->viewport()->mapToGlobal(position));
	});
	// Queued: the view is still handling the drag while the model reports a drop.
	connect(model_, &PlaylistTableModel::items_dropped, this, &PlaylistEditor::move_items, Qt::QueuedConnection);
	connect(model_, &PlaylistTableModel::files_dropped, this, &PlaylistEditor::add_files, Qt::QueuedConnection);
	connect(&document_, &PlaylistDocument::changed, this, &PlaylistEditor::refresh);
	connect(&document_, &PlaylistDocument::playback_changed, this, &PlaylistEditor::schedule_refresh);
}

void PlaylistEditor::set_actions(QAction *add, const QList<QAction *> &toolbar_actions)
{
	auto *button = new QToolButton(media_panel_);
	button->setDefaultAction(add);
	button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	media_panel_->layout()->addWidget(button);
	for (QAction *action : toolbar_actions) {
		if (action)
			toolbar_->addAction(action);
		else
			toolbar_->addSeparator();
	}
}

void PlaylistEditor::schedule_refresh()
{
	refresh_timer_->start();
}

void PlaylistEditor::refresh()
{
	refresh_timer_->stop();
	const core::PlaybackController &controller = document_.controller();
	const core::Playlist &playlist = document_.playlist();
	const bool on_air = controller.state() != core::PlaybackState::stopped;
	const core::MediaItem *current = on_air ? controller.current_item() : nullptr;
	const auto upcoming = on_air ? controller.upcoming_index() : std::nullopt;

	std::vector<PlaylistTableModel::Row> rows;
	rows.reserve(playlist.size());
	// Offsets are only known up to the first item of unknown length, and mean
	// nothing when the order is shuffled.
	std::optional<std::int64_t> offset;
	if (!playlist.shuffle())
		offset = 0;
	for (std::size_t i = 0; i < playlist.size(); ++i) {
		PlaylistTableModel::Row row;
		row.item = playlist.items()[i];
		row.media = describe_(row.item);
		row.start_ms = offset;
		if (current && current->id == row.item.id)
			row.playback = controller.state() == core::PlaybackState::paused
					       ? PlaylistTableModel::Playback::paused
					       : PlaylistTableModel::Playback::on_air;
		else if (upcoming == i)
			row.playback = PlaylistTableModel::Playback::next;
		const std::int64_t length = core::effective_duration_ms(row.media);
		if (offset && length > 0)
			*offset += length;
		else
			offset.reset();
		rows.push_back(std::move(row));
	}

	const std::vector<std::string> selected = selected_ids();
	const bool replaced = model_->set_rows(std::move(rows));
	if (replaced && !selected.empty())
		select_items(selected);
	emit refreshed();
}

// ---------------------------------------------------------------------------
// Selection

std::vector<int> PlaylistEditor::selected_rows() const
{
	std::vector<int> rows;
	for (const QModelIndex &index : table_->selectionModel()->selectedRows())
		rows.push_back(index.row());
	std::sort(rows.begin(), rows.end());
	return rows;
}

std::vector<std::string> PlaylistEditor::selected_ids() const
{
	std::vector<std::string> ids;
	for (int row : selected_rows())
		ids.push_back(model_->rows()[static_cast<std::size_t>(row)].item.id);
	return ids;
}

std::vector<std::string> PlaylistEditor::selected_media_ids() const
{
	QModelIndexList rows = media_view_->selectionModel()->selectedRows();
	std::sort(rows.begin(), rows.end(),
		  [](const QModelIndex &a, const QModelIndex &b) { return a.row() < b.row(); });
	std::vector<std::string> ids;
	for (const QModelIndex &index : rows)
		ids.push_back(ui::to_utf8(index.data(MediaLibraryModel::id_role).toString()));
	return ids;
}

const core::MediaItem *PlaylistEditor::find_item(const std::string &id) const
{
	const auto index = document_.playlist().index_of(id);
	return index ? &document_.playlist().items()[*index] : nullptr;
}

void PlaylistEditor::select_items(const std::vector<std::string> &ids)
{
	const std::set<std::string> wanted(ids.begin(), ids.end());
	QItemSelection selection;
	QModelIndex first;
	for (int row = 0; row < model_->rowCount(); ++row) {
		if (!wanted.count(model_->rows()[static_cast<std::size_t>(row)].item.id))
			continue;
		const QModelIndex index = model_->index(row, 0);
		selection.select(index, index);
		if (!first.isValid())
			first = index;
	}
	if (!first.isValid())
		return;
	QItemSelectionModel *model = table_->selectionModel();
	model->setCurrentIndex(first, QItemSelectionModel::NoUpdate);
	model->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
	table_->scrollTo(first);
}

void PlaylistEditor::select_relative(int offset)
{
	const int count = model_->rowCount();
	if (count == 0)
		return;
	const std::vector<int> rows = selected_rows();
	int row = 0;
	if (!rows.empty())
		row = std::clamp((offset < 0 ? rows.front() : rows.back()) + offset, 0, count - 1);
	select_items({model_->rows()[static_cast<std::size_t>(row)].item.id});
}

void PlaylistEditor::select_all()
{
	if (media_view_->hasFocus())
		media_view_->selectAll();
	else
		table_->selectAll();
}

// ---------------------------------------------------------------------------
// Editing

void PlaylistEditor::insert_items(std::vector<core::MediaItem> items, int row)
{
	core::Playlist playlist = document_.playlist();
	std::size_t position = row < 0 ? playlist.size() : std::min(static_cast<std::size_t>(row), playlist.size());
	std::vector<std::string> ids;
	for (core::MediaItem &item : items) {
		std::string id = item.id;
		if (playlist.insert(position, std::move(item))) {
			++position;
			ids.push_back(std::move(id));
		}
	}
	if (ids.empty())
		return;
	document_.commit(std::move(playlist), ui::text("PlayoutForge.Edit.AddItems"));
	select_items(ids);
}

int PlaylistEditor::add_assets(const std::vector<std::string> &asset_ids, int row)
{
	std::vector<core::MediaItem> items;
	int skipped = 0;
	for (const std::string &id : asset_ids) {
		const core::MediaAsset *asset = library_.find(id);
		if (!asset)
			continue;
		if (is_unavailable(*asset)) {
			++skipped;
			continue;
		}
		if (auto item = core::make_media_item(*asset))
			items.push_back(std::move(item).value());
	}
	const int added = static_cast<int>(items.size());
	if (added == 0 && skipped == 0)
		return 0;
	insert_items(std::move(items), row);
	QString text = ui::text("PlayoutForge.Manager.AddedToPlaylist").arg(added);
	if (skipped > 0)
		text += " " + ui::text("PlayoutForge.Manager.SkippedUnavailable").arg(skipped);
	emit message(text, added == 0);
	return added;
}

void PlaylistEditor::add_files(const QStringList &files, int row)
{
	std::vector<core::MediaItem> items;
	int skipped = 0;
	for (const QString &file : files) {
		const std::string path = ui::to_utf8(QDir::toNativeSeparators(file));
		if (!QFileInfo(file).isFile() || core::media_kind_from_path(path) == core::MediaKind::unknown) {
			++skipped;
			continue;
		}
		// Files from the library bring their title, marks and image duration.
		const core::MediaAsset *asset = library_.find_by_path(path);
		auto item = asset ? core::make_media_item(*asset) : core::make_media_item(path);
		if (item)
			items.push_back(std::move(item).value());
	}
	const std::size_t added = items.size();
	insert_items(std::move(items), row);
	QString text = ui::text("PlayoutForge.Manager.AddedToPlaylist").arg(added);
	if (skipped > 0)
		text += " " + ui::text("PlayoutForge.Manager.ImportedUnsupported").arg(skipped);
	emit message(text, added == 0);
}

void PlaylistEditor::remove_selected()
{
	const std::vector<int> rows = selected_rows();
	if (rows.empty())
		return;
	core::Playlist playlist = document_.playlist();
	for (auto it = rows.rbegin(); it != rows.rend(); ++it)
		(void)playlist.remove(static_cast<std::size_t>(*it));
	// Keep a selection near the removed rows, so Delete can be pressed again.
	std::string next;
	if (!playlist.empty())
		next = playlist.items()[std::min(static_cast<std::size_t>(rows.front()), playlist.size() - 1)].id;
	document_.commit(std::move(playlist), ui::text("PlayoutForge.Edit.RemoveItems"));
	if (!next.empty())
		select_items({next});
	emit message(ui::text("PlayoutForge.Playlist.Removed").arg(rows.size()), false);
}

void PlaylistEditor::duplicate_selected()
{
	const std::vector<int> rows = selected_rows();
	if (rows.empty())
		return;
	core::Playlist playlist = document_.playlist();
	std::vector<std::string> ids;
	std::size_t position = static_cast<std::size_t>(rows.back()) + 1;
	for (int row : rows) {
		core::MediaItem copy = document_.playlist().items()[static_cast<std::size_t>(row)];
		copy.id = core::generate_id();
		ids.push_back(copy.id);
		(void)playlist.insert(position++, std::move(copy));
	}
	document_.commit(std::move(playlist), ui::text("PlayoutForge.Edit.Duplicate"));
	select_items(ids);
}

void PlaylistEditor::move_items(const std::vector<std::string> &ids, int row)
{
	const std::set<std::string> moving(ids.begin(), ids.end());
	std::vector<core::MediaItem> moved;
	std::vector<core::MediaItem> result;
	std::size_t insert_at = 0;
	const auto &items = document_.playlist().items();
	for (std::size_t i = 0; i < items.size(); ++i) {
		if (moving.count(items[i].id)) {
			moved.push_back(items[i]);
			continue;
		}
		result.push_back(items[i]);
		if (static_cast<int>(i) < row)
			insert_at = result.size();
	}
	if (moved.empty())
		return;
	result.insert(result.begin() + static_cast<std::ptrdiff_t>(insert_at), moved.begin(), moved.end());

	core::Playlist playlist = document_.playlist();
	playlist.clear();
	for (core::MediaItem &item : result)
		(void)playlist.add(std::move(item));
	if (document_.commit(std::move(playlist), ui::text("PlayoutForge.Edit.MoveItems")))
		select_items(ids);
}

bool PlaylistEditor::can_move(int offset) const
{
	const std::vector<int> rows = selected_rows();
	return !rows.empty() && (offset < 0 ? rows.front() > 0 : rows.back() < model_->rowCount() - 1);
}

void PlaylistEditor::move_selected(int offset)
{
	if (!can_move(offset))
		return;
	const std::vector<int> rows = selected_rows();
	move_items(selected_ids(), offset < 0 ? rows.front() - 1 : rows.back() + 2);
}

void PlaylistEditor::update_item(core::MediaItem item, const QString &label)
{
	core::Playlist playlist = document_.playlist();
	if (auto result = playlist.update(std::move(item)); !result) {
		emit message(ui::from_utf8(result.error().message), true);
		return;
	}
	document_.commit(std::move(playlist), label);
}

QString PlaylistEditor::summary() const
{
	std::int64_t total = 0;
	bool complete = true;
	for (const PlaylistTableModel::Row &row : model_->rows()) {
		const std::int64_t length = core::effective_duration_ms(row.media);
		total += length;
		complete = complete && length > 0;
	}
	QString text = ui::text("PlayoutForge.Manager.Count").arg(model_->rowCount()) + QString::fromUtf8(" · ") +
		       ui::text(complete ? "PlayoutForge.Playlist.Total" : "PlayoutForge.Playlist.TotalPartial")
			       .arg(ui::format_time(total));
	if (const std::size_t selected = selected_rows().size(); selected > 0)
		text += QString::fromUtf8(" · ") + ui::text("PlayoutForge.Manager.CountSelected").arg(selected);
	return text;
}

// ---------------------------------------------------------------------------
// Layout

void PlaylistEditor::save_layout(QSettings &settings) const
{
	settings.setValue("playlist_splitter", splitter_->saveState());
	settings.setValue("playlist_header", table_->horizontalHeader()->saveState());
}

void PlaylistEditor::restore_layout(const QSettings &settings)
{
	splitter_->restoreState(settings.value("playlist_splitter").toByteArray());
	table_->horizontalHeader()->restoreState(settings.value("playlist_header").toByteArray());
}

void PlaylistEditor::reset_layout()
{
	splitter_->setSizes({230, 470});
	table_->setColumnWidth(PlaylistTableModel::number, 30);
	table_->setColumnWidth(PlaylistTableModel::title, 150);
	table_->setColumnWidth(PlaylistTableModel::status, 80);
	table_->setColumnWidth(PlaylistTableModel::start, 50);
	table_->setColumnWidth(PlaylistTableModel::play_length, 76);
	table_->setColumnWidth(PlaylistTableModel::trim, 110);
	table_->setColumnWidth(PlaylistTableModel::type, 56);
}

} // namespace playoutforge
