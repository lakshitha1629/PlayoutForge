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

#include "playlist-view.hpp"

#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace playoutforge {

namespace {

bool has_external_files(const QDropEvent *event, const QWidget *self)
{
	return event->source() != self && event->mimeData()->hasUrls();
}

} // namespace

PlaylistView::PlaylistView(QWidget *parent) : QListWidget(parent)
{
	setSelectionMode(QAbstractItemView::ExtendedSelection);
	setDragDropMode(QAbstractItemView::InternalMove);
	setDefaultDropAction(Qt::MoveAction);
	setDropIndicatorShown(true);
	setAcceptDrops(true);
	setAlternatingRowColors(true);
	setUniformItemSizes(true);
	setContextMenuPolicy(Qt::CustomContextMenu);
}

void PlaylistView::set_empty_hint(const QString &hint)
{
	empty_hint_ = hint;
	viewport()->update();
}

std::vector<std::string> PlaylistView::item_ids() const
{
	std::vector<std::string> ids;
	ids.reserve(static_cast<std::size_t>(count()));
	for (int row = 0; row < count(); ++row)
		ids.push_back(item(row)->data(Qt::UserRole).toString().toStdString());
	return ids;
}

std::vector<int> PlaylistView::selected_rows() const
{
	std::vector<int> rows;
	for (const QListWidgetItem *entry : selectedItems())
		rows.push_back(row(entry));
	std::sort(rows.begin(), rows.end());
	return rows;
}

void PlaylistView::dragEnterEvent(QDragEnterEvent *event)
{
	if (has_external_files(event, this)) {
		event->setDropAction(Qt::CopyAction);
		event->accept();
		return;
	}
	QListWidget::dragEnterEvent(event);
}

void PlaylistView::dragMoveEvent(QDragMoveEvent *event)
{
	if (has_external_files(event, this)) {
		event->setDropAction(Qt::CopyAction);
		event->accept();
		return;
	}
	QListWidget::dragMoveEvent(event);
}

void PlaylistView::dropEvent(QDropEvent *event)
{
	if (has_external_files(event, this)) {
		QStringList paths;
		for (const QUrl &url : event->mimeData()->urls()) {
			if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile())
				paths.push_back(url.toLocalFile());
		}

		int target = -1;
		if (QListWidgetItem *over = itemAt(event->position().toPoint())) {
			target = row(over);
			if (event->position().y() > visualItemRect(over).center().y())
				++target;
		}

		event->setDropAction(Qt::CopyAction);
		event->accept();
		if (!paths.isEmpty())
			emit files_dropped(paths, target);
		return;
	}

	QListWidget::dropEvent(event);
	if (event->source() == this) {
		// Let the view finish its own bookkeeping before the playlist is rebuilt.
		QTimer::singleShot(0, this, [this] { emit order_changed(); });
	}
}

void PlaylistView::keyPressEvent(QKeyEvent *event)
{
	switch (event->key()) {
	case Qt::Key_Delete:
	case Qt::Key_Backspace:
		emit delete_requested();
		return;
	case Qt::Key_Return:
	case Qt::Key_Enter:
		if (currentRow() >= 0)
			emit play_requested(currentRow());
		return;
	default:
		QListWidget::keyPressEvent(event);
	}
}

void PlaylistView::paintEvent(QPaintEvent *event)
{
	QListWidget::paintEvent(event);
	if (count() > 0 || empty_hint_.isEmpty())
		return;

	QPainter painter(viewport());
	QColor colour = palette().color(QPalette::PlaceholderText);
	painter.setPen(colour);
	const QRect area = viewport()->rect().adjusted(16, 16, -16, -16);
	painter.drawText(area, Qt::AlignCenter | Qt::TextWordWrap, empty_hint_);
}

} // namespace playoutforge
