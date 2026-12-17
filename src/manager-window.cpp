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

#include "manager-window.hpp"

#include "media-library-model.hpp"
#include "playlist-document.hpp"
#include "playlist-editor.hpp"
#include "preview-engine.hpp"
#include "preview-panel.hpp"
#include "ui-helpers.hpp"

#include <plugin-support.h>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyle>
#include <QTableView>
#include <QThreadPool>
#include <QTimer>
#include <QToolBar>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <map>
#include <set>

#ifndef PLUGIN_WEBSITE
#define PLUGIN_WEBSITE ""
#endif

namespace playoutforge {

namespace {

constexpr const char *log_component = "manager";
constexpr int save_delay_ms = 750;
constexpr int duplicate_delay_ms = 500;
constexpr int watch_delay_ms = 2000;
constexpr int max_scan_files = 20000;
constexpr int any_value = -1;
constexpr int duplicates_value = -2;

enum ViewMode { table_mode = 0, grid_mode = 1, empty_mode = 2 };

const char *const media_extensions[] = {"mp4", "m4v",  "mov", "mkv",  "webm", "avi", "flv",  "ts",   "mts", "m2ts",
					"mpg", "mpeg", "wmv", "mp3",  "wav",  "aac", "m4a",  "flac", "ogg", "opus",
					"wma", "png",  "jpg", "jpeg", "bmp",  "gif", "webp", "tga"};

QString media_file_filter()
{
	QStringList patterns;
	for (const char *extension : media_extensions)
		patterns << QString("*.%1").arg(QString::fromLatin1(extension));
	return ui::text("PlayoutForge.Media.FileFilter").arg(patterns.join(' ')) + ";;" +
	       ui::text("PlayoutForge.Dialog.AllFiles");
}

bool is_supported(const QString &file)
{
	return core::media_kind_from_path(ui::to_utf8(file)) != core::MediaKind::unknown;
}

// Collects supported media files below the folders. Runs on a worker thread.
QStringList collect_media_files(const QStringList &folders)
{
	QStringList files;
	for (const QString &folder : folders) {
		QDirIterator it(folder, QDir::Files | QDir::Readable | QDir::NoDotAndDotDot,
				QDirIterator::Subdirectories);
		while (it.hasNext() && files.size() < max_scan_files) {
			const QString file = it.next();
			if (is_supported(file))
				files << file;
		}
	}
	files.sort(Qt::CaseInsensitive);
	return files;
}

// Runs `work` on the global thread pool and hands its result to `done` on the
// UI thread, unless `receiver` has been destroyed by then.
template<typename Receiver, typename Work, typename Done>
void run_in_background(Receiver *receiver, Work work, Done done)
{
	QPointer<Receiver> guard(receiver);
	QThreadPool::globalInstance()->start([guard, work = std::move(work), done = std::move(done)]() mutable {
		auto result = work();
		QMetaObject::invokeMethod(
			qApp,
			[guard, done = std::move(done), result = std::move(result)]() mutable {
				if (guard)
					done(*guard, std::move(result));
			},
			Qt::QueuedConnection);
	});
}

QLabel *value_label(QWidget *parent)
{
	auto *label = new QLabel(parent);
	label->setTextInteractionFlags(Qt::TextSelectableByMouse);
	label->setWordWrap(true);
	label->setMinimumWidth(1);
	return label;
}

QString format_rate(double fps)
{
	return fps > 0.0 ? QString::number(fps, 'f', fps == static_cast<int>(fps) ? 0 : 2) : QString();
}

} // namespace

ManagerWindow::ManagerWindow(const core::Logger &logger, std::filesystem::path config_dir, PlaylistDocument &playlist,
			     QWidget *parent)
	: QMainWindow(parent, Qt::Window),
	  logger_(logger),
	  config_dir_(std::move(config_dir)),
	  playlist_(playlist)
{
	setObjectName("PlayoutForgeManager");
	setWindowTitle(ui::text("PlayoutForge.Manager.Title"));
	setAcceptDrops(true);
	resize(1440, 900);

	std::error_code ec;
	std::filesystem::create_directories(config_dir_ / "thumbnails", ec);
	settings_ = new QSettings(ui::from_path(config_dir_ / "manager.ini"), QSettings::IniFormat, this);

	inspector_ = new MediaInspector(config_dir_ / "thumbnails", this);
	engine_ = new PreviewEngine(this);
	model_ = new MediaLibraryModel(
		library_, [this](const std::string &id) { return inspector_->thumbnail_file(id); }, this);
	proxy_ = new MediaFilterProxy(this);
	proxy_->setSourceModel(model_);

	save_timer_ = new QTimer(this);
	save_timer_->setSingleShot(true);
	save_timer_->setInterval(save_delay_ms);
	connect(save_timer_, &QTimer::timeout, this, &ManagerWindow::save_library);

	duplicate_timer_ = new QTimer(this);
	duplicate_timer_->setSingleShot(true);
	duplicate_timer_->setInterval(duplicate_delay_ms);
	connect(duplicate_timer_, &QTimer::timeout, this, &ManagerWindow::refresh_duplicates);

	watch_timer_ = new QTimer(this);
	watch_timer_->setSingleShot(true);
	watch_timer_->setInterval(watch_delay_ms);
	connect(watch_timer_, &QTimer::timeout, this, [this] {
		QStringList folders = changed_folders_;
		changed_folders_.clear();
		folders.removeDuplicates();
		scan_folders(folders, false);
	});

	watcher_ = new QFileSystemWatcher(this);
	connect(watcher_, &QFileSystemWatcher::directoryChanged, this, [this](const QString &folder) {
		changed_folders_ << folder;
		watch_timer_->start();
	});

	build_actions();
	build_menus();

	main_splitter_ = new QSplitter(Qt::Horizontal, this);
	main_splitter_->setObjectName("MainSplitter");
	main_splitter_->setChildrenCollapsible(false);
	main_splitter_->addWidget(build_navigation());

	content_splitter_ = new QSplitter(Qt::Horizontal, main_splitter_);
	content_splitter_->setObjectName("ContentSplitter");
	content_splitter_->setChildrenCollapsible(false);
	page_stack_ = new QStackedWidget(content_splitter_);
	page_stack_->insertWidget(library_page, build_library_page());
	page_stack_->insertWidget(playlist_page, build_playlist_page());
	content_splitter_->addWidget(page_stack_);

	side_splitter_ = new QSplitter(Qt::Vertical, content_splitter_);
	side_splitter_->setObjectName("SideSplitter");
	side_splitter_->setChildrenCollapsible(false);
	preview_panel_ = new PreviewPanel(*engine_, side_splitter_);
	preview_panel_->set_marks_setter(
		[this](std::int64_t in_ms, std::optional<std::int64_t> out_ms) { return set_marks(in_ms, out_ms); });
	side_splitter_->addWidget(preview_panel_);
	properties_stack_ = new QStackedWidget(side_splitter_);
	properties_stack_->insertWidget(library_page, build_properties());
	properties_stack_->insertWidget(playlist_page, build_item_properties());
	side_splitter_->addWidget(properties_stack_);
	content_splitter_->addWidget(side_splitter_);
	main_splitter_->addWidget(content_splitter_);
	setCentralWidget(main_splitter_);
	reset_layout();

	count_label_ = new QLabel(this);
	inspect_label_ = new QLabel(this);
	statusBar()->addPermanentWidget(inspect_label_);
	statusBar()->addPermanentWidget(count_label_);

	connect(inspector_, &MediaInspector::inspected, this, &ManagerWindow::on_inspected);
	connect(inspector_, &MediaInspector::busy_changed, this, [this](int pending) {
		inspect_label_->setText(pending > 0 ? ui::text("PlayoutForge.Manager.Inspecting").arg(pending)
						    : QString());
	});
	connect(preview_panel_, &PreviewPanel::previous_requested, this, [this] { select_relative(-1); });
	connect(preview_panel_, &PreviewPanel::next_requested, this, [this] { select_relative(1); });
	connect(preview_panel_, &PreviewPanel::poster_captured, this, &ManagerWindow::on_poster_captured);
	connect(preview_panel_, &PreviewPanel::message, this, &ManagerWindow::show_message);
	connect(preview_panel_, &PreviewPanel::loop_changed, this, [this](bool on) {
		const QSignalBlocker block(loop_action_);
		loop_action_->setChecked(on);
	});
	auto sync_preview_actions = [this] {
		const bool loaded = engine_->asset().has_value();
		const bool video = loaded && engine_->asset()->kind == core::MediaKind::video;
		const bool timed = loaded && engine_->asset()->kind != core::MediaKind::image;
		for (QAction *action : {play_action_, stop_action_, restart_action_, loop_action_, listen_action_})
			action->setEnabled(loaded);
		for (QAction *action : {step_back_action_, step_forward_action_})
			action->setEnabled(video);
		// Poster frames belong to library items, not to playlist items.
		poster_action_->setEnabled(video && library_.find(engine_->asset()->id));
		for (QAction *action : {mark_in_action_, mark_out_action_, clear_marks_action_})
			action->setEnabled(timed);
		play_action_->setText(ui::text(engine_->state() == PreviewEngine::State::playing
						       ? "PlayoutForge.Manager.Action.Pause"
						       : "PlayoutForge.Manager.Action.Play"));
		const QSignalBlocker block(listen_action_);
		listen_action_->setChecked(engine_->monitoring());
	};
	connect(engine_, &PreviewEngine::state_changed, this, sync_preview_actions);
	connect(engine_, &PreviewEngine::monitoring_blocked, this, sync_preview_actions);
	sync_preview_actions();

	load_library();
	editor_->refresh();
	restore_layout();
	refresh_status();
	refresh_properties();
}

ManagerWindow::~ManagerWindow()
{
	shutdown();
}

void ManagerWindow::open()
{
	if (isMinimized())
		showNormal();
	else
		show();
	raise();
	activateWindow();
}

void ManagerWindow::shutdown() noexcept
{
	if (shut_down_)
		return;
	shut_down_ = true;
	try {
		save_layout();
		save_timer_->stop();
		save_library();
		watcher_->disconnect(this);
		engine_->unload();
	} catch (...) {
		logger_.log(core::LogLevel::error, log_component, "unexpected error while closing the Manager");
	}
}

// ---------------------------------------------------------------------------
// Construction

void ManagerWindow::build_actions()
{
	auto make = [this](const char *key, const QKeySequence &shortcut = {}) {
		auto *action = new QAction(ui::text(key), this);
		if (!shortcut.isEmpty())
			action->setShortcut(shortcut);
		addAction(action);
		return action;
	};
	QStyle *s = style();

	import_files_action_ = make("PlayoutForge.Manager.Action.ImportFiles", QKeySequence(Qt::CTRL | Qt::Key_I));
	import_files_action_->setIcon(s->standardIcon(QStyle::SP_FileIcon));
	import_folder_action_ =
		make("PlayoutForge.Manager.Action.ImportFolder", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_I));
	import_folder_action_->setIcon(s->standardIcon(QStyle::SP_DirIcon));
	watch_folder_action_ = make("PlayoutForge.Manager.Action.WatchFolder");
	close_action_ = make("PlayoutForge.Manager.Action.Close", QKeySequence(Qt::CTRL | Qt::Key_W));

	undo_action_ = make("PlayoutForge.Manager.Action.Undo", QKeySequence::Undo);
	undo_action_->setIcon(s->standardIcon(QStyle::SP_ArrowBack));
	redo_action_ = make("PlayoutForge.Manager.Action.Redo");
	redo_action_->setShortcuts(
		{QKeySequence(Qt::CTRL | Qt::Key_Y), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)});
	redo_action_->setIcon(s->standardIcon(QStyle::SP_ArrowForward));
	duplicate_action_ = make("PlayoutForge.Manager.Action.Duplicate", QKeySequence(Qt::CTRL | Qt::Key_D));
	move_up_action_ = make("PlayoutForge.Manager.Action.MoveUp", QKeySequence(Qt::ALT | Qt::Key_Up));
	move_up_action_->setIcon(s->standardIcon(QStyle::SP_ArrowUp));
	move_down_action_ = make("PlayoutForge.Manager.Action.MoveDown", QKeySequence(Qt::ALT | Qt::Key_Down));
	move_down_action_->setIcon(s->standardIcon(QStyle::SP_ArrowDown));
	select_all_action_ = make("PlayoutForge.Manager.Action.SelectAll", QKeySequence::SelectAll);
	remove_action_ = make("PlayoutForge.Manager.Action.Remove", QKeySequence::Delete);
	relink_action_ = make("PlayoutForge.Manager.Action.Relink");
	relink_missing_action_ = make("PlayoutForge.Manager.Action.RelinkMissing");
	category_action_ = make("PlayoutForge.Manager.Action.SetCategory");
	reinspect_action_ = make("PlayoutForge.Manager.Action.Reinspect", QKeySequence(Qt::Key_F5));
	add_to_playlist_action_ =
		make("PlayoutForge.Manager.Action.AddToPlaylist", QKeySequence(Qt::CTRL | Qt::Key_Return));
	add_to_playlist_action_->setIcon(s->standardIcon(QStyle::SP_ArrowRight));
	show_in_folder_action_ = make("PlayoutForge.Manager.Action.ShowInFolder");

	table_view_action_ = make("PlayoutForge.Manager.Action.TableView", QKeySequence(Qt::CTRL | Qt::Key_1));
	table_view_action_->setIcon(s->standardIcon(QStyle::SP_FileDialogDetailedView));
	grid_view_action_ = make("PlayoutForge.Manager.Action.ThumbnailView", QKeySequence(Qt::CTRL | Qt::Key_2));
	grid_view_action_->setIcon(s->standardIcon(QStyle::SP_FileDialogListView));
	for (QAction *action : {table_view_action_, grid_view_action_})
		action->setCheckable(true);
	auto *view_group = new QActionGroup(this);
	view_group->addAction(table_view_action_);
	view_group->addAction(grid_view_action_);
	table_view_action_->setChecked(true);
	duplicates_action_ = make("PlayoutForge.Manager.Action.DuplicatesOnly");
	duplicates_action_->setCheckable(true);
	floating_action_ =
		make("PlayoutForge.Manager.Action.FloatingPreview", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P));
	fullscreen_action_ = make("PlayoutForge.Manager.Action.FullscreenPreview", QKeySequence(Qt::Key_F11));
	reset_layout_action_ = make("PlayoutForge.Manager.Action.ResetLayout");

	play_action_ = make("PlayoutForge.Manager.Action.Play", QKeySequence(Qt::Key_Space));
	stop_action_ = make("PlayoutForge.Manager.Action.Stop");
	restart_action_ = make("PlayoutForge.Manager.Action.Restart", QKeySequence(Qt::Key_Home));
	previous_action_ = make("PlayoutForge.Manager.Action.PreviousMedia", QKeySequence(Qt::Key_PageUp));
	next_action_ = make("PlayoutForge.Manager.Action.NextMedia", QKeySequence(Qt::Key_PageDown));
	step_back_action_ = make("PlayoutForge.Manager.Action.StepBack", QKeySequence(Qt::Key_Comma));
	step_forward_action_ = make("PlayoutForge.Manager.Action.StepForward", QKeySequence(Qt::Key_Period));
	mark_in_action_ = make("PlayoutForge.Manager.Action.MarkIn", QKeySequence(Qt::Key_I));
	mark_out_action_ = make("PlayoutForge.Manager.Action.MarkOut", QKeySequence(Qt::Key_O));
	clear_marks_action_ = make("PlayoutForge.Manager.Action.ClearMarks");
	loop_action_ = make("PlayoutForge.Manager.Action.Loop", QKeySequence(Qt::Key_L));
	loop_action_->setCheckable(true);
	listen_action_ = make("PlayoutForge.Manager.Action.Listen", QKeySequence(Qt::Key_M));
	listen_action_->setCheckable(true);
	poster_action_ = make("PlayoutForge.Manager.Action.Poster", QKeySequence(Qt::Key_P));

	help_action_ = make("PlayoutForge.Manager.Action.Website");
	about_action_ = make("PlayoutForge.Manager.Action.About");

	connect(import_files_action_, &QAction::triggered, this, &ManagerWindow::import_files);
	connect(import_folder_action_, &QAction::triggered, this, &ManagerWindow::import_folder);
	connect(watch_folder_action_, &QAction::triggered, this, &ManagerWindow::watch_folder);
	connect(close_action_, &QAction::triggered, this, &QWidget::close);
	connect(select_all_action_, &QAction::triggered, this, [this] {
		if (auto *edit = qobject_cast<QLineEdit *>(focusWidget()))
			edit->selectAll();
		else if (on_playlist_page())
			editor_->select_all();
		else
			current_view()->selectAll();
	});
	connect(remove_action_, &QAction::triggered, this, &ManagerWindow::remove_selected);
	connect(undo_action_, &QAction::triggered, &playlist_, &PlaylistDocument::undo);
	connect(redo_action_, &QAction::triggered, &playlist_, &PlaylistDocument::redo);
	connect(duplicate_action_, &QAction::triggered, this, [this] { editor_->duplicate_selected(); });
	connect(move_up_action_, &QAction::triggered, this, [this] { editor_->move_selected(-1); });
	connect(move_down_action_, &QAction::triggered, this, [this] { editor_->move_selected(1); });
	connect(relink_action_, &QAction::triggered, this, &ManagerWindow::relink_selected);
	connect(relink_missing_action_, &QAction::triggered, this, &ManagerWindow::relink_missing_from_folder);
	connect(category_action_, &QAction::triggered, this, &ManagerWindow::set_category_for_selected);
	connect(reinspect_action_, &QAction::triggered, this, &ManagerWindow::reinspect_selected);
	connect(add_to_playlist_action_, &QAction::triggered, this, &ManagerWindow::add_selected_to_playlist);
	connect(show_in_folder_action_, &QAction::triggered, this, &ManagerWindow::show_in_folder);
	connect(table_view_action_, &QAction::triggered, this, [this] { set_view_mode(table_mode); });
	connect(grid_view_action_, &QAction::triggered, this, [this] { set_view_mode(grid_mode); });
	connect(duplicates_action_, &QAction::toggled, this, [this] { apply_filter(); });
	connect(floating_action_, &QAction::triggered, this, [this] { preview_panel_->show_floating(false); });
	connect(fullscreen_action_, &QAction::triggered, this, [this] { preview_panel_->show_floating(true); });
	connect(reset_layout_action_, &QAction::triggered, this, &ManagerWindow::reset_layout);

	connect(play_action_, &QAction::triggered, this, [this] { engine_->toggle_play(); });
	connect(stop_action_, &QAction::triggered, this, [this] { engine_->stop(); });
	connect(restart_action_, &QAction::triggered, this, [this] { engine_->restart(); });
	connect(previous_action_, &QAction::triggered, this, [this] { select_relative(-1); });
	connect(next_action_, &QAction::triggered, this, [this] { select_relative(1); });
	connect(step_back_action_, &QAction::triggered, this, [this] { engine_->step(-1); });
	connect(step_forward_action_, &QAction::triggered, this, [this] { engine_->step(1); });
	connect(mark_in_action_, &QAction::triggered, this, [this] { preview_panel_->mark_in(); });
	connect(mark_out_action_, &QAction::triggered, this, [this] { preview_panel_->mark_out(); });
	connect(clear_marks_action_, &QAction::triggered, this, [this] { preview_panel_->clear_marks(); });
	connect(loop_action_, &QAction::toggled, this, [this](bool on) { preview_panel_->set_loop(on); });
	connect(listen_action_, &QAction::triggered, this, [this] { preview_panel_->toggle_monitoring(); });
	connect(poster_action_, &QAction::triggered, this, [this] { preview_panel_->set_poster_frame(); });

	connect(help_action_, &QAction::triggered, this, [] {
		const QString website = QString::fromUtf8(PLUGIN_WEBSITE);
		if (!website.isEmpty())
			QDesktopServices::openUrl(QUrl(website));
	});
	help_action_->setVisible(!QString::fromUtf8(PLUGIN_WEBSITE).isEmpty());
	connect(about_action_, &QAction::triggered, this, [this] {
		QMessageBox::about(this, ui::text("PlayoutForge.Manager.Action.About"),
				   ui::text("PlayoutForge.Manager.AboutText").arg(QString::fromUtf8(PLUGIN_VERSION)));
	});
}

void ManagerWindow::build_menus()
{
	QMenu *file = menuBar()->addMenu(ui::text("PlayoutForge.Manager.Menu.File"));
	file->addAction(import_files_action_);
	file->addAction(import_folder_action_);
	file->addSeparator();
	file->addAction(watch_folder_action_);
	watched_menu_ = file->addMenu(ui::text("PlayoutForge.Manager.Menu.WatchedFolders"));
	file->addSeparator();
	file->addAction(close_action_);

	QMenu *edit = menuBar()->addMenu(ui::text("PlayoutForge.Manager.Menu.Edit"));
	edit->addAction(undo_action_);
	edit->addAction(redo_action_);
	edit->addSeparator();
	edit->addAction(select_all_action_);
	edit->addSeparator();
	edit->addAction(add_to_playlist_action_);
	edit->addAction(duplicate_action_);
	edit->addAction(move_up_action_);
	edit->addAction(move_down_action_);
	edit->addSeparator();
	edit->addAction(category_action_);
	edit->addSeparator();
	edit->addAction(relink_action_);
	edit->addAction(relink_missing_action_);
	edit->addAction(reinspect_action_);
	edit->addAction(show_in_folder_action_);
	edit->addSeparator();
	edit->addAction(remove_action_);

	QMenu *view = menuBar()->addMenu(ui::text("PlayoutForge.Manager.Menu.View"));
	view->addAction(table_view_action_);
	view->addAction(grid_view_action_);
	view->addAction(duplicates_action_);
	view->addSeparator();
	view->addAction(floating_action_);
	view->addAction(fullscreen_action_);
	view->addSeparator();
	view->addAction(reset_layout_action_);

	QMenu *playback = menuBar()->addMenu(ui::text("PlayoutForge.Manager.Menu.Playback"));
	playback->setToolTipsVisible(true);
	playback->addAction(play_action_);
	playback->addAction(stop_action_);
	playback->addAction(restart_action_);
	playback->addSeparator();
	playback->addAction(previous_action_);
	playback->addAction(next_action_);
	playback->addAction(step_back_action_);
	playback->addAction(step_forward_action_);
	playback->addSeparator();
	playback->addAction(mark_in_action_);
	playback->addAction(mark_out_action_);
	playback->addAction(clear_marks_action_);
	playback->addAction(poster_action_);
	playback->addSeparator();
	playback->addAction(loop_action_);
	playback->addAction(listen_action_);

	QMenu *help = menuBar()->addMenu(ui::text("PlayoutForge.Manager.Menu.Help"));
	help->addAction(help_action_);
	help->addAction(about_action_);

	QToolBar *toolbar = addToolBar(ui::text("PlayoutForge.Manager.Toolbar"));
	toolbar->setObjectName("MainToolbar");
	toolbar->setMovable(false);
	toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	toolbar->addAction(import_files_action_);
	toolbar->addAction(import_folder_action_);
	toolbar->addSeparator();
	toolbar->addAction(add_to_playlist_action_);
	toolbar->addSeparator();
	toolbar->addAction(table_view_action_);
	toolbar->addAction(grid_view_action_);
}

QWidget *ManagerWindow::build_navigation()
{
	navigation_ = new QTreeWidget(this);
	navigation_->setHeaderHidden(true);
	navigation_->setRootIsDecorated(false);
	navigation_->setMinimumWidth(120);
	navigation_->setAccessibleName(ui::text("PlayoutForge.Manager.Navigation"));

	// Only sections that exist are listed; later increments add their own.
	auto *content = new QTreeWidgetItem(navigation_, {ui::text("PlayoutForge.Manager.Nav.Content")});
	content->setFlags(Qt::ItemIsEnabled);
	QFont bold = content->font(0);
	bold.setBold(true);
	content->setFont(0, bold);
	auto *library = new QTreeWidgetItem(content, {ui::text("PlayoutForge.Manager.Nav.MediaLibrary")});
	library->setData(0, Qt::UserRole, library_page);
	library->setIcon(0, style()->standardIcon(QStyle::SP_DirIcon));
	auto *playlist = new QTreeWidgetItem(content, {ui::text("PlayoutForge.Manager.Nav.Playlist")});
	playlist->setData(0, Qt::UserRole, playlist_page);
	playlist->setIcon(0, style()->standardIcon(QStyle::SP_FileDialogListView));
	navigation_->expandAll();
	navigation_->setCurrentItem(library);
	connect(navigation_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
		if (item && item->data(0, Qt::UserRole).isValid())
			set_page(item->data(0, Qt::UserRole).toInt());
	});
	return navigation_;
}

QWidget *ManagerWindow::build_library_page()
{
	auto *page = new QWidget(this);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(4, 4, 4, 4);
	layout->setSpacing(4);

	auto *filters = new QHBoxLayout();
	search_edit_ = new QLineEdit(page);
	search_edit_->setPlaceholderText(ui::text("PlayoutForge.Manager.Search"));
	search_edit_->setClearButtonEnabled(true);
	search_edit_->setAccessibleName(ui::text("PlayoutForge.Manager.Search"));
	kind_combo_ = new QComboBox(page);
	kind_combo_->addItem(ui::text("PlayoutForge.Manager.Filter.AllTypes"), any_value);
	for (auto kind : {core::MediaKind::video, core::MediaKind::audio, core::MediaKind::image})
		kind_combo_->addItem(kind_text(kind), static_cast<int>(kind));
	status_combo_ = new QComboBox(page);
	status_combo_->addItem(ui::text("PlayoutForge.Manager.Filter.AllStatuses"), any_value);
	for (auto status : {core::MediaStatus::ok, core::MediaStatus::warning, core::MediaStatus::missing,
			    core::MediaStatus::unreadable, core::MediaStatus::pending})
		status_combo_->addItem(status_text(status), static_cast<int>(status));
	status_combo_->addItem(ui::text("PlayoutForge.Media.Status.Duplicate"), duplicates_value);
	category_combo_ = new QComboBox(page);
	category_combo_->addItem(ui::text("PlayoutForge.Manager.Filter.AllCategories"), QString());
	category_combo_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
	kind_combo_->setToolTip(ui::text("PlayoutForge.Manager.Filter.Type.Tip"));
	status_combo_->setToolTip(ui::text("PlayoutForge.Manager.Filter.Status.Tip"));
	category_combo_->setToolTip(ui::text("PlayoutForge.Manager.Filter.Category.Tip"));
	filters->addWidget(search_edit_, 1);
	filters->addWidget(kind_combo_);
	filters->addWidget(status_combo_);
	filters->addWidget(category_combo_);
	layout->addLayout(filters);

	view_stack_ = new QStackedWidget(page);

	table_view_ = new QTableView(view_stack_);
	table_view_->setModel(proxy_);
	table_view_->setSelectionBehavior(QAbstractItemView::SelectRows);
	table_view_->setSelectionMode(QAbstractItemView::ExtendedSelection);
	table_view_->setSortingEnabled(true);
	table_view_->sortByColumn(MediaLibraryModel::name, Qt::AscendingOrder);
	table_view_->setAlternatingRowColors(true);
	table_view_->setWordWrap(false);
	table_view_->setDragEnabled(true);
	table_view_->setDragDropMode(QAbstractItemView::DragOnly);
	table_view_->setContextMenuPolicy(Qt::CustomContextMenu);
	table_view_->setIconSize(QSize(40, 22));
	table_view_->verticalHeader()->hide();
	table_view_->verticalHeader()->setDefaultSectionSize(26);
	table_view_->horizontalHeader()->setStretchLastSection(true);
	table_view_->horizontalHeader()->setSectionsMovable(true);
	table_view_->horizontalHeader()->setHighlightSections(false);
	table_view_->setColumnWidth(MediaLibraryModel::name, 260);
	table_view_->setAccessibleName(ui::text("PlayoutForge.Manager.Nav.MediaLibrary"));

	grid_view_ = new QListView(view_stack_);
	grid_view_->setModel(proxy_);
	grid_view_->setModelColumn(MediaLibraryModel::name);
	grid_view_->setViewMode(QListView::IconMode);
	grid_view_->setIconSize(QSize(160, 90));
	grid_view_->setGridSize(QSize(184, 134));
	grid_view_->setResizeMode(QListView::Adjust);
	grid_view_->setMovement(QListView::Static);
	grid_view_->setUniformItemSizes(true);
	grid_view_->setWordWrap(true);
	grid_view_->setTextElideMode(Qt::ElideMiddle);
	grid_view_->setSelectionMode(QAbstractItemView::ExtendedSelection);
	grid_view_->setDragEnabled(true);
	grid_view_->setDragDropMode(QAbstractItemView::DragOnly);
	grid_view_->setContextMenuPolicy(Qt::CustomContextMenu);
	// Both views share one selection.
	QItemSelectionModel *unused = grid_view_->selectionModel();
	grid_view_->setSelectionModel(table_view_->selectionModel());
	delete unused;

	empty_label_ = new QLabel(ui::text("PlayoutForge.Manager.Empty"), view_stack_);
	empty_label_->setAlignment(Qt::AlignCenter);
	empty_label_->setWordWrap(true);
	empty_label_->setStyleSheet(QString("color: %1;").arg(ui::colour_muted));

	view_stack_->insertWidget(table_mode, table_view_);
	view_stack_->insertWidget(grid_mode, grid_view_);
	view_stack_->insertWidget(empty_mode, empty_label_);
	layout->addWidget(view_stack_, 1);

	connect(search_edit_, &QLineEdit::textChanged, this, &ManagerWindow::apply_filter);
	for (QComboBox *combo : {kind_combo_, status_combo_, category_combo_})
		connect(combo, &QComboBox::currentIndexChanged, this, &ManagerWindow::apply_filter);
	connect(table_view_->selectionModel(), &QItemSelectionModel::selectionChanged, this,
		&ManagerWindow::on_selection_changed);
	for (QAbstractItemView *view :
	     {static_cast<QAbstractItemView *>(table_view_), static_cast<QAbstractItemView *>(grid_view_)}) {
		connect(view, &QWidget::customContextMenuRequested, this, &ManagerWindow::show_context_menu);
		connect(view, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex &index) {
			const std::string id = ui::to_utf8(index.data(MediaLibraryModel::id_role).toString());
			preview_asset(id);
			if (engine_->asset() && engine_->asset()->id == id)
				engine_->play();
		});
	}
	connect(proxy_, &QAbstractItemModel::rowsInserted, this, &ManagerWindow::refresh_status);
	connect(proxy_, &QAbstractItemModel::rowsRemoved, this, &ManagerWindow::refresh_status);
	connect(proxy_, &QAbstractItemModel::modelReset, this, &ManagerWindow::refresh_status);
	connect(proxy_, &QAbstractItemModel::layoutChanged, this, &ManagerWindow::refresh_status);
	return page;
}

QWidget *ManagerWindow::build_properties()
{
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	properties_ = new QWidget(scroll);
	auto *layout = new QVBoxLayout(properties_);
	layout->setContentsMargins(4, 4, 4, 4);

	properties_header_ = new QLabel(properties_);
	QFont bold = properties_header_->font();
	bold.setBold(true);
	properties_header_->setFont(bold);
	properties_header_->setWordWrap(true);
	layout->addWidget(properties_header_);

	properties_form_widget_ = new QWidget(properties_);
	auto *form = new QFormLayout(properties_form_widget_);
	form->setContentsMargins(0, 0, 0, 0);
	form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
	form->setRowWrapPolicy(QFormLayout::WrapLongRows);

	title_edit_ = new QLineEdit(properties_form_widget_);
	category_edit_ = new QComboBox(properties_form_widget_);
	category_edit_->setEditable(true);
	category_edit_->setInsertPolicy(QComboBox::NoInsert);
	category_edit_->lineEdit()->setPlaceholderText(ui::text("PlayoutForge.Manager.Prop.NoCategory"));
	image_duration_spin_ = new QDoubleSpinBox(properties_form_widget_);
	image_duration_spin_->setRange(0.1, 86400.0);
	image_duration_spin_->setDecimals(1);
	image_duration_spin_->setSuffix(" s");
	image_duration_spin_->setToolTip(ui::text("PlayoutForge.Manager.Prop.ImageDuration.Tip"));
	image_duration_label_ =
		new QLabel(ui::text("PlayoutForge.Manager.Prop.ImageDuration"), properties_form_widget_);

	auto *path_row = new QWidget(properties_form_widget_);
	auto *path_layout = new QVBoxLayout(path_row);
	path_layout->setContentsMargins(0, 0, 0, 0);
	path_value_ = value_label(path_row);
	auto *path_buttons = new QHBoxLayout();
	auto *relink = new QPushButton(ui::text("PlayoutForge.Manager.Action.Relink"), path_row);
	auto *reveal = new QPushButton(ui::text("PlayoutForge.Manager.Action.ShowInFolder"), path_row);
	path_buttons->addWidget(relink);
	path_buttons->addWidget(reveal);
	path_buttons->addStretch();
	path_layout->addWidget(path_value_);
	path_layout->addLayout(path_buttons);

	type_value_ = value_label(properties_form_widget_);
	status_value_ = value_label(properties_form_widget_);
	duration_value_ = value_label(properties_form_widget_);
	trim_value_ = value_label(properties_form_widget_);
	video_value_ = value_label(properties_form_widget_);
	audio_value_ = value_label(properties_form_widget_);
	file_value_ = value_label(properties_form_widget_);
	poster_value_ = value_label(properties_form_widget_);

	form->addRow(ui::text("PlayoutForge.Manager.Prop.Title"), title_edit_);
	form->addRow(ui::text("PlayoutForge.Manager.Prop.Category"), category_edit_);
	form->addRow(image_duration_label_, image_duration_spin_);
	form->addRow(ui::text("PlayoutForge.Manager.Prop.Type"), type_value_);
	form->addRow(ui::text("PlayoutForge.Manager.Prop.Status"), status_value_);
	form->addRow(ui::text("PlayoutForge.Manager.Prop.Duration"), duration_value_);
	form->addRow(ui::text("PlayoutForge.Manager.Prop.Trim"), trim_value_);
	form->addRow(ui::text("PlayoutForge.Manager.Prop.Video"), video_value_);
	form->addRow(ui::text("PlayoutForge.Manager.Prop.Audio"), audio_value_);
	form->addRow(ui::text("PlayoutForge.Manager.Prop.File"), file_value_);
	form->addRow(ui::text("PlayoutForge.Manager.Prop.Poster"), poster_value_);
	form->addRow(ui::text("PlayoutForge.Manager.Prop.Path"), path_row);
	layout->addWidget(properties_form_widget_);
	layout->addStretch();
	scroll->setWidget(properties_);

	connect(title_edit_, &QLineEdit::editingFinished, this, &ManagerWindow::apply_title);
	connect(category_edit_->lineEdit(), &QLineEdit::editingFinished, this, &ManagerWindow::apply_category);
	connect(category_edit_, &QComboBox::activated, this, [this](int) { apply_category(); });
	connect(image_duration_spin_, &QDoubleSpinBox::editingFinished, this, &ManagerWindow::apply_image_duration);
	connect(relink, &QPushButton::clicked, this, &ManagerWindow::relink_selected);
	connect(reveal, &QPushButton::clicked, this, &ManagerWindow::show_in_folder);
	return scroll;
}

// ---------------------------------------------------------------------------
// Library persistence

void ManagerWindow::load_library()
{
	const auto file = config_dir_ / "library.json";
	std::error_code ec;
	if (std::filesystem::exists(file, ec)) {
		auto loaded = core::load_library(file);
		if (loaded) {
			library_ = std::move(loaded).value();
		} else {
			logger_.logf(core::LogLevel::error, log_component, "could not load the media library: {}",
				     loaded.error().message);
			show_message(
				ui::text("PlayoutForge.Manager.LoadFailed").arg(ui::from_utf8(loaded.error().message)),
				true);
		}
	}
	model_->refresh();
	refresh_categories();
	refresh_duplicates();
	rebuild_watch_menu();

	// Re-check every file in the background: this finds files that went
	// missing or changed while OBS was closed. Thumbnails are only made when
	// none is cached yet.
	for (const core::MediaAsset &asset : library_.assets())
		inspector_->inspect(asset, !QFileInfo::exists(inspector_->thumbnail_file(asset.id)));

	QStringList folders;
	for (const std::string &folder : library_.watch_folders())
		folders << ui::from_utf8(folder);
	if (!folders.isEmpty())
		scan_folders(folders, false);
}

void ManagerWindow::schedule_save()
{
	save_timer_->start();
}

void ManagerWindow::save_library()
{
	if (auto result = core::save_library(config_dir_ / "library.json", library_); !result)
		logger_.logf(core::LogLevel::error, log_component, "could not save the media library: {}",
			     result.error().message);
}

// ---------------------------------------------------------------------------
// Importing

void ManagerWindow::import_files()
{
	const QString start = settings_->value("last_folder").toString();
	const QStringList files = QFileDialog::getOpenFileNames(
		this, ui::text("PlayoutForge.Manager.Action.ImportFiles"), start, media_file_filter());
	if (files.isEmpty())
		return;
	settings_->setValue("last_folder", QFileInfo(files.front()).absolutePath());
	add_files(files);
}

void ManagerWindow::import_folder()
{
	const QString folder = QFileDialog::getExistingDirectory(
		this, ui::text("PlayoutForge.Manager.Action.ImportFolder"), settings_->value("last_folder").toString());
	if (folder.isEmpty())
		return;
	settings_->setValue("last_folder", folder);
	scan_folders({folder}, true);
}

void ManagerWindow::add_paths(const QStringList &paths)
{
	QStringList files;
	QStringList folders;
	for (const QString &path : paths) {
		const QFileInfo info(path);
		if (info.isDir())
			folders << info.absoluteFilePath();
		else if (info.isFile())
			files << info.absoluteFilePath();
	}
	if (!files.isEmpty())
		add_files(files);
	if (!folders.isEmpty())
		scan_folders(folders, true);
}

void ManagerWindow::add_files(const QStringList &files)
{
	if (shut_down_)
		return;

	std::vector<core::MediaAsset> candidates;
	int unsupported = 0;
	int existing = 0;
	for (const QString &file : files) {
		const std::string path = ui::to_utf8(QDir::toNativeSeparators(QFileInfo(file).absoluteFilePath()));
		if (core::media_kind_from_path(path) == core::MediaKind::unknown) {
			++unsupported;
			continue;
		}
		const bool known =
			library_.find_by_path(path) != nullptr ||
			std::any_of(candidates.begin(), candidates.end(),
				    [&path](const core::MediaAsset &a) { return core::same_path(a.path, path); });
		if (known) {
			++existing;
			continue;
		}
		auto asset = core::make_media_asset(path);
		if (!asset) {
			++unsupported;
			continue;
		}
		candidates.push_back(std::move(asset).value());
	}

	if (!candidates.empty()) {
		const bool was_empty = library_.size() == 0;
		model_->begin_append(static_cast<int>(candidates.size()));
		int failed = 0;
		for (const core::MediaAsset &asset : candidates) {
			if (!library_.add(asset))
				++failed;
		}
		model_->end_append();
		if (failed > 0)
			model_->refresh();
		for (const core::MediaAsset &asset : candidates)
			inspector_->inspect(asset);
		schedule_save();
		if (was_empty)
			set_view_mode(settings_->value("view_mode", table_mode).toInt());
	}

	logger_.logf(core::LogLevel::info, log_component, "imported {} file(s), {} already in library, {} unsupported",
		     candidates.size(), existing, unsupported);
	QString text = ui::text("PlayoutForge.Manager.Imported").arg(candidates.size());
	if (existing > 0)
		text += " " + ui::text("PlayoutForge.Manager.ImportedExisting").arg(existing);
	if (unsupported > 0)
		text += " " + ui::text("PlayoutForge.Manager.ImportedUnsupported").arg(unsupported);
	show_message(text, false);
	refresh_status();
}

void ManagerWindow::scan_folders(const QStringList &folders, bool report)
{
	if (folders.isEmpty() || shut_down_)
		return;
	if (report)
		statusBar()->showMessage(ui::text("PlayoutForge.Manager.Scanning"));
	run_in_background(
		this, [folders] { return collect_media_files(folders); },
		[report](ManagerWindow &self, QStringList files) {
			if (self.shut_down_)
				return;
			if (report) {
				self.add_files(files);
				return;
			}
			// Watch-folder scans only add new files, and stay quiet when nothing changed.
			QStringList fresh;
			for (const QString &file : files) {
				const std::string path = ui::to_utf8(QDir::toNativeSeparators(file));
				if (!self.library_.find_by_path(path))
					fresh << file;
			}
			if (!fresh.isEmpty())
				self.add_files(fresh);
		});
}

void ManagerWindow::watch_folder()
{
	const QString folder = QFileDialog::getExistingDirectory(
		this, ui::text("PlayoutForge.Manager.Action.WatchFolder"), settings_->value("last_folder").toString());
	if (folder.isEmpty())
		return;
	const QString native = QDir::toNativeSeparators(folder);
	if (auto result = library_.add_watch_folder(ui::to_utf8(native)); !result) {
		show_message(ui::from_utf8(result.error().message), true);
		return;
	}
	schedule_save();
	rebuild_watch_menu();
	scan_folders({native}, true);
}

void ManagerWindow::unwatch_folder(const QString &folder)
{
	library_.remove_watch_folder(ui::to_utf8(folder));
	schedule_save();
	rebuild_watch_menu();
	show_message(ui::text("PlayoutForge.Manager.Unwatched").arg(folder), false);
}

void ManagerWindow::rebuild_watch_menu()
{
	watched_menu_->clear();
	if (!watcher_->directories().isEmpty())
		watcher_->removePaths(watcher_->directories());

	const auto &folders = library_.watch_folders();
	watched_menu_->setEnabled(!folders.empty());
	for (const std::string &folder : folders) {
		const QString path = ui::from_utf8(folder);
		QMenu *entry = watched_menu_->addMenu(path);
		connect(entry->addAction(ui::text("PlayoutForge.Manager.Action.ScanNow")), &QAction::triggered, this,
			[this, path] { scan_folders({path}, true); });
		connect(entry->addAction(ui::text("PlayoutForge.Manager.Action.StopWatching")), &QAction::triggered,
			this, [this, path] { unwatch_folder(path); });
		if (QFileInfo(path).isDir())
			watcher_->addPath(path);
	}
}

// ---------------------------------------------------------------------------
// Library editing

void ManagerWindow::remove_selected()
{
	if (on_playlist_page()) {
		editor_->remove_selected();
		return;
	}
	const std::vector<std::string> ids = selected_ids();
	if (ids.empty())
		return;
	const auto answer = QMessageBox::question(this, ui::text("PlayoutForge.Manager.Action.Remove"),
						  ui::text("PlayoutForge.Manager.RemoveConfirm").arg(ids.size()));
	if (answer != QMessageBox::Yes)
		return;

	if (engine_->asset() && std::find(ids.begin(), ids.end(), engine_->asset()->id) != ids.end())
		engine_->unload();
	for (const std::string &id : ids) {
		if (library_.remove(id))
			inspector_->remove_thumbnail(id);
	}
	model_->refresh();
	refresh_categories();
	refresh_duplicates();
	schedule_save();
	refresh_properties();
	show_message(ui::text("PlayoutForge.Manager.Removed").arg(ids.size()), false);
}

void ManagerWindow::relink_selected()
{
	const std::vector<std::string> ids = selected_ids();
	if (ids.size() != 1)
		return;
	const core::MediaAsset *asset = library_.find(ids.front());
	if (!asset)
		return;
	const QString start = QFileInfo(ui::from_utf8(asset->path)).absolutePath();
	const QString file = QFileDialog::getOpenFileName(this, ui::text("PlayoutForge.Manager.Action.Relink"), start,
							  media_file_filter());
	if (file.isEmpty())
		return;
	const std::string id = asset->id;
	if (auto result = library_.relink(id, ui::to_utf8(QDir::toNativeSeparators(file))); !result) {
		show_message(ui::from_utf8(result.error().message), true);
		return;
	}
	inspector_->remove_thumbnail(id);
	model_->asset_changed(id, true);
	if (const core::MediaAsset *relinked = library_.find(id)) {
		inspector_->inspect(*relinked);
		if (engine_->asset() && engine_->asset()->id == id)
			engine_->load(*relinked);
	}
	schedule_save();
	refresh_properties();
	duplicate_timer_->start();
}

void ManagerWindow::relink_missing_from_folder()
{
	std::size_t missing = 0;
	for (const core::MediaAsset &asset : library_.assets())
		missing += asset.status == core::MediaStatus::missing ? 1 : 0;
	if (missing == 0) {
		show_message(ui::text("PlayoutForge.Manager.NothingMissing"), false);
		return;
	}
	const QString folder = QFileDialog::getExistingDirectory(this,
								 ui::text("PlayoutForge.Manager.Action.RelinkMissing"),
								 settings_->value("last_folder").toString());
	if (folder.isEmpty())
		return;
	statusBar()->showMessage(ui::text("PlayoutForge.Manager.Scanning"));
	run_in_background(
		this, [folder] { return collect_media_files({folder}); },
		[](ManagerWindow &self, QStringList files) {
			if (self.shut_down_)
				return;
			// Match by file name; names found more than once are ambiguous and skipped.
			std::map<QString, QStringList> by_name;
			for (const QString &file : files)
				by_name[QFileInfo(file).fileName().toLower()] << file;

			std::vector<std::pair<std::string, std::string>> relinks;
			for (const core::MediaAsset &asset : self.library_.assets()) {
				if (asset.status != core::MediaStatus::missing)
					continue;
				const auto it = by_name.find(QFileInfo(ui::from_utf8(asset.path)).fileName().toLower());
				if (it != by_name.end() && it->second.size() == 1)
					relinks.emplace_back(asset.id,
							     ui::to_utf8(QDir::toNativeSeparators(it->second.front())));
			}
			int relinked = 0;
			for (const auto &[id, path] : relinks) {
				if (!self.library_.relink(id, path))
					continue;
				++relinked;
				self.inspector_->remove_thumbnail(id);
				if (const core::MediaAsset *asset = self.library_.find(id))
					self.inspector_->inspect(*asset);
			}
			self.model_->refresh();
			self.schedule_save();
			self.refresh_properties();
			self.show_message(ui::text("PlayoutForge.Manager.Relinked").arg(relinked), false);
		});
}

void ManagerWindow::set_category_for_selected()
{
	const std::vector<std::string> ids = selected_ids();
	if (ids.empty())
		return;
	QStringList categories;
	for (const std::string &category : library_.categories())
		categories << ui::from_utf8(category);
	const core::MediaAsset *first = library_.find(ids.front());
	const int current =
		first ? std::max<int>(0, static_cast<int>(categories.indexOf(ui::from_utf8(first->category)))) : 0;
	bool ok = false;
	const QString category = QInputDialog::getItem(this, ui::text("PlayoutForge.Manager.Action.SetCategory"),
						       ui::text("PlayoutForge.Manager.CategoryPrompt").arg(ids.size()),
						       categories, current, true, &ok)
					 .trimmed();
	if (!ok)
		return;
	for (const std::string &id : ids) {
		if (const core::MediaAsset *asset = library_.find(id)) {
			core::MediaAsset copy = *asset;
			copy.category = ui::to_utf8(category);
			update_asset(std::move(copy));
		}
	}
	refresh_categories();
}

void ManagerWindow::reinspect_selected()
{
	if (on_playlist_page()) {
		for (const std::string &id : editor_->selected_ids()) {
			const core::MediaItem *item = editor_->find_item(id);
			if (!item)
				continue;
			if (const core::MediaAsset *asset = library_.find_by_path(item->path))
				inspector_->inspect(*asset, false);
			else
				playlist_media_.erase(item->path);
		}
		editor_->refresh();
		return;
	}
	for (const std::string &id : selected_ids()) {
		if (const core::MediaAsset *asset = library_.find(id))
			inspector_->inspect(*asset);
	}
}

void ManagerWindow::add_selected_to_playlist()
{
	editor_->add_assets(on_playlist_page() ? editor_->selected_media_ids() : selected_ids());
}

void ManagerWindow::show_in_folder()
{
	std::string path;
	if (on_playlist_page()) {
		const auto ids = editor_->selected_ids();
		if (const core::MediaItem *item = ids.empty() ? nullptr : editor_->find_item(ids.front()))
			path = item->path;
	} else if (const auto ids = selected_ids(); !ids.empty()) {
		if (const core::MediaAsset *asset = library_.find(ids.front()))
			path = asset->path;
	}
	if (path.empty())
		return;
	const QFileInfo info(ui::from_utf8(path));
	if (info.exists()) {
#ifdef _WIN32
		QProcess::startDetached("explorer.exe",
					{"/select,", QDir::toNativeSeparators(info.absoluteFilePath())});
#else
		QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
#endif
	} else if (info.dir().exists()) {
		QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
	} else {
		show_message(ui::text("PlayoutForge.Manager.FolderMissing"), true);
	}
}

void ManagerWindow::on_inspected(const InspectionResult &result)
{
	if (shut_down_)
		return;
	const auto external = playlist_media_.find(result.path);
	if (external != playlist_media_.end() && external->second.id == result.id) {
		external->second.status = result.status;
		external->second.status_detail = result.detail;
		external->second.metadata = result.metadata;
		editor_->schedule_refresh();
		return;
	}
	const core::MediaAsset *current = library_.find(result.id);
	// Ignore results for removed assets or for a path that has since been relinked.
	if (!current || !core::same_path(current->path, result.path))
		return;

	core::MediaAsset asset = *current;
	asset.status = result.status;
	asset.status_detail = result.detail;
	if (result.status == core::MediaStatus::ok || result.status == core::MediaStatus::warning) {
		asset.metadata = result.metadata;
		asset.fingerprint = result.fingerprint;
	}
	// Marks that no longer fit the media (for example after a relink to a
	// shorter file) are cleared rather than kept in an invalid state.
	if (!core::set_marks(asset, asset.mark_in_ms, asset.mark_out_ms)) {
		asset.mark_in_ms = 0;
		asset.mark_out_ms.reset();
	}
	if (asset == *current && !result.has_thumbnail)
		return;
	update_asset(std::move(asset), result.has_thumbnail);
	duplicate_timer_->start();
}

void ManagerWindow::update_asset(core::MediaAsset asset, bool thumbnail_changed)
{
	const std::string id = asset.id;
	if (auto result = library_.update(std::move(asset)); !result) {
		show_message(ui::from_utf8(result.error().message), true);
		return;
	}
	model_->asset_changed(id, thumbnail_changed);
	editor_->schedule_refresh();
	const core::MediaAsset *updated = library_.find(id);
	if (updated && engine_->asset() && engine_->asset()->id == id) {
		if (updated->status == core::MediaStatus::missing || updated->status == core::MediaStatus::unreadable) {
			// The previewed file has gone: release it instead of waiting for it to open.
			engine_->unload();
			statusBar()->showMessage(ui::text("PlayoutForge.Manager.CannotPreview")
							 .arg(ui::from_utf8(updated->title),
							      status_text(updated->status)),
						 5000);
		} else {
			engine_->update_asset(*updated);
		}
	}
	schedule_save();
	const std::vector<std::string> ids = selected_ids();
	if (ids.size() == 1 && ids.front() == id)
		refresh_properties();
}

void ManagerWindow::refresh_duplicates()
{
	std::set<std::string> ids;
	for (const auto &group : library_.duplicate_groups())
		ids.insert(group.begin(), group.end());
	model_->set_duplicates(std::move(ids));
}

void ManagerWindow::apply_filter()
{
	core::LibraryFilter filter;
	filter.text = ui::to_utf8(search_edit_->text().trimmed());
	if (const int kind = kind_combo_->currentData().toInt(); kind >= 0)
		filter.kind = static_cast<core::MediaKind>(kind);
	const int status = status_combo_->currentData().toInt();
	if (status >= 0)
		filter.status = static_cast<core::MediaStatus>(status);
	filter.category = ui::to_utf8(category_combo_->currentData().toString());
	const bool duplicates = status == duplicates_value || duplicates_action_->isChecked();
	{
		const QSignalBlocker block(duplicates_action_);
		duplicates_action_->setChecked(duplicates);
	}
	proxy_->set_filter(std::move(filter), duplicates);
	refresh_status();
}

void ManagerWindow::refresh_categories()
{
	const QString selected = category_combo_->currentData().toString();
	const QString edited = category_edit_->currentText();
	const QSignalBlocker block_filter(category_combo_);
	const QSignalBlocker block_edit(category_edit_);
	while (category_combo_->count() > 1)
		category_combo_->removeItem(1);
	category_edit_->clear();
	category_edit_->addItem(QString());
	for (const std::string &category : library_.categories()) {
		category_combo_->addItem(ui::from_utf8(category), ui::from_utf8(category));
		category_edit_->addItem(ui::from_utf8(category));
	}
	const int index = category_combo_->findData(selected);
	category_combo_->setCurrentIndex(std::max(0, index));
	category_edit_->setEditText(edited);
	if (index < 0 && !selected.isEmpty())
		apply_filter();
}

void ManagerWindow::show_context_menu(const QPoint &position)
{
	auto *view = qobject_cast<QAbstractItemView *>(sender());
	if (!view)
		return;
	const bool has_selection = !selected_ids().empty();
	const bool single = selected_ids().size() == 1;

	QMenu menu(this);
	QAction *preview = menu.addAction(ui::text("PlayoutForge.Manager.Action.Preview"));
	preview->setEnabled(single);
	menu.addAction(add_to_playlist_action_);
	menu.addSeparator();
	menu.addAction(category_action_);
	menu.addAction(relink_action_);
	menu.addAction(reinspect_action_);
	menu.addAction(show_in_folder_action_);
	menu.addSeparator();
	menu.addAction(remove_action_);
	for (QAction *action :
	     {add_to_playlist_action_, category_action_, reinspect_action_, show_in_folder_action_, remove_action_})
		action->setEnabled(has_selection);
	relink_action_->setEnabled(single);
	if (!has_selection) {
		menu.addSeparator();
		menu.addAction(import_files_action_);
		menu.addAction(import_folder_action_);
	}
	QAction *chosen = menu.exec(view->viewport()->mapToGlobal(position));
	if (chosen == preview) {
		const auto ids = selected_ids();
		if (!ids.empty())
			preview_asset(ids.front());
	}
	refresh_status();
}

// ---------------------------------------------------------------------------
// Selection and preview

QAbstractItemView *ManagerWindow::current_view() const
{
	if (view_stack_->currentIndex() == grid_mode)
		return grid_view_;
	return table_view_;
}

std::vector<std::string> ManagerWindow::selected_ids() const
{
	QModelIndexList rows = table_view_->selectionModel()->selectedRows(MediaLibraryModel::name);
	if (rows.isEmpty()) {
		// The grid view selects single cells of the name column.
		for (const QModelIndex &index : table_view_->selectionModel()->selectedIndexes()) {
			if (index.column() == MediaLibraryModel::name)
				rows << index;
		}
	}
	std::sort(rows.begin(), rows.end(),
		  [](const QModelIndex &a, const QModelIndex &b) { return a.row() < b.row(); });
	std::vector<std::string> ids;
	ids.reserve(static_cast<std::size_t>(rows.size()));
	for (const QModelIndex &index : rows)
		ids.push_back(ui::to_utf8(index.data(MediaLibraryModel::id_role).toString()));
	return ids;
}

void ManagerWindow::on_selection_changed()
{
	if (on_playlist_page())
		return;
	const std::vector<std::string> ids = selected_ids();
	// Selecting media only loads it into the isolated preview, paused. Nothing
	// is sent to the programme output.
	if (ids.size() == 1)
		preview_asset(ids.front());
	refresh_properties();
	refresh_status();
}

void ManagerWindow::select_relative(int offset)
{
	if (on_playlist_page()) {
		editor_->select_relative(offset);
		return;
	}
	const int rows = proxy_->rowCount();
	if (rows == 0)
		return;
	QItemSelectionModel *selection = table_view_->selectionModel();
	const QModelIndex current = selection->currentIndex();
	const int row = current.isValid() ? std::clamp(current.row() + offset, 0, rows - 1) : 0;
	const QModelIndex target = proxy_->index(row, MediaLibraryModel::name);
	selection->setCurrentIndex(target, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
	current_view()->scrollTo(target);
}

void ManagerWindow::preview_asset(const std::string &id)
{
	const core::MediaAsset *asset = library_.find(id);
	if (!asset)
		return;
	if (engine_->asset() && engine_->asset()->id == id)
		return;
	if (asset->status == core::MediaStatus::missing || asset->status == core::MediaStatus::unreadable) {
		engine_->unload();
		statusBar()->showMessage(ui::text("PlayoutForge.Manager.CannotPreview")
						 .arg(ui::from_utf8(asset->title), status_text(asset->status)),
					 5000);
		return;
	}
	engine_->load(*asset);
}

core::Result<void> ManagerWindow::set_marks(std::int64_t in_ms, std::optional<std::int64_t> out_ms)
{
	if (!engine_->asset())
		return core::make_error(core::ErrorCode::invalid_argument, "nothing is loaded in the preview");
	if (const core::MediaItem *item = editor_->find_item(engine_->asset()->id)) {
		// A playlist item has its own marks; the library keeps its defaults.
		core::MediaAsset media = describe_item(*item);
		if (auto result = core::set_marks(media, in_ms, out_ms); !result)
			return result;
		core::MediaItem edited = *item;
		edited.mark_in_ms = media.mark_in_ms;
		edited.mark_out_ms = media.mark_out_ms;
		editor_->update_item(std::move(edited), ui::text("PlayoutForge.Edit.Trim"));
		return {};
	}
	const core::MediaAsset *asset = library_.find(engine_->asset()->id);
	if (!asset)
		return core::make_error(core::ErrorCode::not_found, "the previewed media is no longer in the library");
	core::MediaAsset copy = *asset;
	if (auto result = core::set_marks(copy, in_ms, out_ms); !result)
		return result;
	update_asset(std::move(copy));
	return {};
}

void ManagerWindow::on_poster_captured(const QImage &frame, std::int64_t position_ms)
{
	if (!engine_->asset())
		return;
	if (frame.isNull()) {
		show_message(ui::text("PlayoutForge.Manager.PosterFailed"), true);
		return;
	}
	const core::MediaAsset *asset = library_.find(engine_->asset()->id);
	if (!asset) {
		show_message(ui::text("PlayoutForge.Playlist.PosterInLibrary"), false);
		return;
	}
	const QImage thumbnail = frame.scaled(320, 180, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	if (!inspector_->store_thumbnail(asset->id, thumbnail)) {
		show_message(ui::text("PlayoutForge.Manager.PosterFailed"), true);
		return;
	}
	core::MediaAsset copy = *asset;
	copy.poster_ms = position_ms;
	update_asset(std::move(copy), true);
	statusBar()->showMessage(ui::text("PlayoutForge.Manager.PosterSet").arg(format_duration(position_ms)), 4000);
}

// ---------------------------------------------------------------------------
// Properties

void ManagerWindow::refresh_properties()
{
	const std::vector<std::string> ids = selected_ids();
	const core::MediaAsset *asset = ids.size() == 1 ? library_.find(ids.front()) : nullptr;
	properties_form_widget_->setVisible(asset != nullptr);
	if (!asset) {
		properties_header_->setText(
			ids.empty() ? ui::text("PlayoutForge.Manager.Prop.NoSelection")
				    : ui::text("PlayoutForge.Manager.Prop.MultipleSelected").arg(ids.size()));
		return;
	}

	properties_header_->setText(ui::text("PlayoutForge.Manager.Prop.Header"));
	if (!title_edit_->hasFocus())
		title_edit_->setText(ui::from_utf8(asset->title));
	if (!category_edit_->lineEdit()->hasFocus()) {
		const QSignalBlocker block(category_edit_);
		category_edit_->setEditText(ui::from_utf8(asset->category));
	}
	const bool image = asset->kind == core::MediaKind::image;
	image_duration_label_->setVisible(image);
	image_duration_spin_->setVisible(image);
	if (image && !image_duration_spin_->hasFocus()) {
		const QSignalBlocker block(image_duration_spin_);
		image_duration_spin_->setValue(static_cast<double>(asset->image_duration_ms) / 1000.0);
	}

	const core::MediaMetadata &m = asset->metadata;
	type_value_->setText(kind_text(asset->kind));
	QString status = status_text(asset->status);
	if (model_->is_duplicate(asset->id))
		status += ", " + ui::text("PlayoutForge.Media.Status.Duplicate");
	if (!asset->status_detail.empty())
		status += "\n" + ui::from_utf8(asset->status_detail);
	status_value_->setText(status);
	const bool problem = asset->status == core::MediaStatus::missing ||
			     asset->status == core::MediaStatus::unreadable;
	status_value_->setStyleSheet(problem ? QString("color: %1;").arg(ui::colour_error)
				     : asset->status == core::MediaStatus::warning
					     ? QString("color: %1;").arg(ui::colour_warning)
					     : QString());

	duration_value_->setText(image ? QString::fromUtf8("—") : format_duration(m.duration_ms));
	if (image) {
		trim_value_->setText(
			ui::text("PlayoutForge.Manager.Prop.ImagePlays").arg(format_duration(asset->image_duration_ms)));
	} else if (asset->mark_in_ms > 0 || asset->mark_out_ms) {
		trim_value_->setText(ui::text("PlayoutForge.Manager.Prop.TrimRange")
					     .arg(format_duration(asset->mark_in_ms),
						  asset->mark_out_ms ? format_duration(*asset->mark_out_ms)
								     : ui::text("PlayoutForge.Preview.End"),
						  format_duration(core::effective_duration_ms(*asset))));
	} else {
		trim_value_->setText(ui::text("PlayoutForge.Preview.NoMarks"));
	}

	QStringList video;
	if (m.width > 0)
		video << QString("%1×%2").arg(m.width).arg(m.height);
	if (m.frame_rate > 0.0)
		video << ui::text("PlayoutForge.Manager.Prop.Fps").arg(format_rate(m.frame_rate));
	if (m.bitrate > 0)
		video << ui::text("PlayoutForge.Manager.Prop.Kbps").arg(m.bitrate / 1000);
	video_value_->setText(video.isEmpty() ? QString::fromUtf8("—") : video.join(", "));

	QStringList audio;
	if (m.audio_channels > 0)
		audio << ui::text("PlayoutForge.Manager.Prop.Channels").arg(m.audio_channels);
	if (m.sample_rate > 0)
		audio << QString("%1 Hz").arg(m.sample_rate);
	audio_value_->setText(audio.isEmpty() ? QString::fromUtf8("—") : audio.join(", "));

	QString file = format_size(m.file_size);
	if (m.modified > 0)
		file += ", " + QLocale().toString(QDateTime::fromSecsSinceEpoch(m.modified), QLocale::ShortFormat);
	file_value_->setText(file);
	poster_value_->setText(asset->poster_ms ? format_duration(*asset->poster_ms)
						: ui::text("PlayoutForge.Manager.Prop.PosterAuto"));
	path_value_->setText(ui::from_utf8(asset->path));
}

void ManagerWindow::apply_title()
{
	const std::vector<std::string> ids = selected_ids();
	const core::MediaAsset *asset = ids.size() == 1 ? library_.find(ids.front()) : nullptr;
	const QString title = title_edit_->text().trimmed();
	if (!asset)
		return;
	if (title.isEmpty()) {
		title_edit_->setText(ui::from_utf8(asset->title));
		return;
	}
	if (ui::to_utf8(title) == asset->title)
		return;
	core::MediaAsset copy = *asset;
	copy.title = ui::to_utf8(title);
	update_asset(std::move(copy));
}

void ManagerWindow::apply_category()
{
	const std::vector<std::string> ids = selected_ids();
	const core::MediaAsset *asset = ids.size() == 1 ? library_.find(ids.front()) : nullptr;
	if (!asset)
		return;
	const std::string category = ui::to_utf8(category_edit_->currentText().trimmed());
	if (category == asset->category)
		return;
	core::MediaAsset copy = *asset;
	copy.category = category;
	update_asset(std::move(copy));
	refresh_categories();
}

void ManagerWindow::apply_image_duration()
{
	const std::vector<std::string> ids = selected_ids();
	const core::MediaAsset *asset = ids.size() == 1 ? library_.find(ids.front()) : nullptr;
	if (!asset || asset->kind != core::MediaKind::image)
		return;
	const auto duration = static_cast<std::int64_t>(image_duration_spin_->value() * 1000.0 + 0.5);
	if (duration == asset->image_duration_ms)
		return;
	core::MediaAsset copy = *asset;
	if (auto result = core::set_image_duration(copy, duration); !result) {
		show_message(ui::from_utf8(result.error().message), true);
		return;
	}
	update_asset(std::move(copy));
}

// ---------------------------------------------------------------------------
// Playlist page

QWidget *ManagerWindow::build_playlist_page()
{
	editor_ = new PlaylistEditor(
		playlist_, library_, *model_, [this](const core::MediaItem &item) { return describe_item(item); },
		this);
	editor_->set_actions(add_to_playlist_action_, {undo_action_, redo_action_, nullptr, move_up_action_,
						       move_down_action_, duplicate_action_, remove_action_});
	connect(editor_, &PlaylistEditor::selection_changed, this, &ManagerWindow::on_item_selection_changed);
	connect(editor_, &PlaylistEditor::refreshed, this, &ManagerWindow::on_playlist_refreshed);
	connect(editor_, &PlaylistEditor::media_selected, this, &ManagerWindow::preview_asset);
	connect(editor_, &PlaylistEditor::media_selection_changed, this, &ManagerWindow::refresh_status);
	connect(editor_, &PlaylistEditor::preview_requested, this, [this] { engine_->play(); });
	connect(editor_, &PlaylistEditor::context_menu_requested, this, &ManagerWindow::show_item_context_menu);
	connect(editor_, &PlaylistEditor::message, this, &ManagerWindow::show_message);
	return editor_;
}

QWidget *ManagerWindow::build_item_properties()
{
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	auto *panel = new QWidget(scroll);
	auto *layout = new QVBoxLayout(panel);
	layout->setContentsMargins(4, 4, 4, 4);

	item_header_ = new QLabel(panel);
	QFont bold = item_header_->font();
	bold.setBold(true);
	item_header_->setFont(bold);
	item_header_->setWordWrap(true);
	layout->addWidget(item_header_);

	item_form_widget_ = new QWidget(panel);
	auto *form = new QFormLayout(item_form_widget_);
	form->setContentsMargins(0, 0, 0, 0);
	form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
	form->setRowWrapPolicy(QFormLayout::WrapLongRows);

	item_title_edit_ = new QLineEdit(item_form_widget_);
	form->addRow(ui::text("PlayoutForge.Manager.Prop.Title"), item_title_edit_);

	item_image_duration_label_ = new QLabel(ui::text("PlayoutForge.Manager.Prop.ImageDuration"), item_form_widget_);
	item_image_duration_spin_ = new QDoubleSpinBox(item_form_widget_);
	item_image_duration_spin_->setRange(0.1, 86400.0);
	item_image_duration_spin_->setDecimals(1);
	item_image_duration_spin_->setSuffix(" s");
	form->addRow(item_image_duration_label_, item_image_duration_spin_);

	item_trim_label_ = new QLabel(ui::text("PlayoutForge.Manager.Prop.Trim"), item_form_widget_);
	item_trim_value_ = value_label(item_form_widget_);
	item_trim_value_->setToolTip(ui::text("PlayoutForge.Playlist.Trim.Tip"));
	form->addRow(item_trim_label_, item_trim_value_);
	item_trim_row_ = new QWidget(item_form_widget_);
	auto *trim_buttons = new QHBoxLayout(item_trim_row_);
	trim_buttons->setContentsMargins(0, 0, 0, 0);
	item_library_marks_button_ = new QPushButton(ui::text("PlayoutForge.Playlist.UseLibraryMarks"), item_trim_row_);
	item_library_marks_button_->setToolTip(ui::text("PlayoutForge.Playlist.UseLibraryMarks.Tip"));
	item_reset_marks_button_ = new QPushButton(ui::text("PlayoutForge.Playlist.PlayWholeFile"), item_trim_row_);
	trim_buttons->addWidget(item_library_marks_button_);
	trim_buttons->addWidget(item_reset_marks_button_);
	trim_buttons->addStretch();
	form->addRow(QString(), item_trim_row_);

	item_duration_value_ = value_label(item_form_widget_);
	item_status_value_ = value_label(item_form_widget_);
	item_path_value_ = value_label(item_form_widget_);
	form->addRow(ui::text("PlayoutForge.Playlist.FileDuration"), item_duration_value_);
	form->addRow(ui::text("PlayoutForge.Manager.Prop.Status"), item_status_value_);
	form->addRow(ui::text("PlayoutForge.Manager.Prop.Path"), item_path_value_);
	layout->addWidget(item_form_widget_);

	// Below the form: this note comes and goes with playout, and must not move
	// the fields and buttons while they are being used.
	item_on_air_note_ = new QLabel(ui::text("PlayoutForge.Playlist.OnAirNote"), panel);
	item_on_air_note_->setWordWrap(true);
	item_on_air_note_->setStyleSheet(QString("color: %1;").arg(ui::colour_warning));
	layout->addWidget(item_on_air_note_);
	layout->addStretch();
	scroll->setWidget(panel);

	connect(item_title_edit_, &QLineEdit::editingFinished, this, &ManagerWindow::edit_item_title);
	connect(item_image_duration_spin_, &QDoubleSpinBox::editingFinished, this,
		&ManagerWindow::edit_item_image_duration);
	connect(item_library_marks_button_, &QPushButton::clicked, this, &ManagerWindow::use_library_marks);
	connect(item_reset_marks_button_, &QPushButton::clicked, this, &ManagerWindow::reset_item_marks);
	return scroll;
}

bool ManagerWindow::on_playlist_page() const
{
	return page_stack_ && page_stack_->currentIndex() == playlist_page;
}

void ManagerWindow::set_page(int page)
{
	const bool changed = page_stack_->currentIndex() != page;
	page_stack_->setCurrentIndex(page);
	properties_stack_->setCurrentIndex(page);
	if (changed && engine_->state() == PreviewEngine::State::playing)
		engine_->pause();
	if (page == playlist_page) {
		editor_->refresh();
		on_item_selection_changed();
	} else {
		on_selection_changed();
	}
}

core::MediaAsset ManagerWindow::describe_item(const core::MediaItem &item)
{
	core::MediaAsset media;
	if (const core::MediaAsset *asset = library_.find_by_path(item.path)) {
		media = *asset;
	} else if (const auto known = playlist_media_.find(item.path); known != playlist_media_.end()) {
		media = known->second;
	} else if (auto made = core::make_media_asset(item.path)) {
		// Not in the library: read its details in the background.
		media = made.value();
		playlist_media_.emplace(item.path, media);
		inspector_->inspect(media, false);
	} else {
		// A network stream or another format OBS may be able to play.
		media.path = item.path;
		media.status = core::MediaStatus::ok;
	}
	media.id = item.id;
	media.title = item.title;
	media.mark_in_ms = item.mark_in_ms;
	media.mark_out_ms = item.mark_out_ms;
	media.image_duration_ms = item.image_duration_ms;
	media.poster_ms.reset();
	return media;
}

const core::MediaItem *ManagerWindow::selected_item() const
{
	const std::vector<std::string> ids = editor_->selected_ids();
	return ids.size() == 1 ? editor_->find_item(ids.front()) : nullptr;
}

void ManagerWindow::preview_item(const core::MediaItem &item)
{
	if (engine_->asset() && engine_->asset()->id == item.id)
		return;
	const core::MediaAsset media = describe_item(item);
	if (media.kind == core::MediaKind::unknown || media.status == core::MediaStatus::missing ||
	    media.status == core::MediaStatus::unreadable) {
		engine_->unload();
		if (media.kind != core::MediaKind::unknown)
			statusBar()->showMessage(ui::text("PlayoutForge.Manager.CannotPreview")
							 .arg(ui::from_utf8(media.title), status_text(media.status)),
						 5000);
		return;
	}
	engine_->load(media);
}

void ManagerWindow::on_item_selection_changed()
{
	if (!on_playlist_page())
		return;
	// As in the library, selecting an item only loads the isolated preview.
	if (const core::MediaItem *item = selected_item())
		preview_item(*item);
	refresh_item_properties();
	refresh_status();
}

void ManagerWindow::on_playlist_refreshed()
{
	// Keep the preview in step with the item it shows.
	if (engine_->asset() && !library_.find(engine_->asset()->id)) {
		const core::MediaItem *item = editor_->find_item(engine_->asset()->id);
		const core::MediaAsset media = item ? describe_item(*item) : core::MediaAsset();
		if (!item || media.status == core::MediaStatus::missing ||
		    media.status == core::MediaStatus::unreadable)
			engine_->unload();
		else if (media != *engine_->asset())
			engine_->update_asset(media);
	}
	refresh_item_properties();
	refresh_status();
}

void ManagerWindow::show_item_context_menu(const QPoint &global_position)
{
	QMenu menu(this);
	menu.addAction(play_action_);
	menu.addSeparator();
	menu.addAction(move_up_action_);
	menu.addAction(move_down_action_);
	menu.addAction(duplicate_action_);
	menu.addSeparator();
	menu.addAction(reinspect_action_);
	menu.addAction(show_in_folder_action_);
	menu.addSeparator();
	menu.addAction(remove_action_);
	menu.exec(global_position);
}

void ManagerWindow::refresh_item_properties()
{
	const core::MediaItem *item = selected_item();
	item_form_widget_->setVisible(item != nullptr);
	if (!item) {
		item_on_air_note_->hide();
		const std::size_t count = editor_->selected_ids().size();
		item_header_->setText(count == 0 ? ui::text("PlayoutForge.Manager.Prop.NoSelection")
						 : ui::text("PlayoutForge.Manager.Prop.MultipleSelected").arg(count));
		return;
	}

	const core::MediaAsset media = describe_item(*item);
	const bool image = media.kind == core::MediaKind::image;
	const core::PlaybackController &controller = playlist_.controller();
	const bool on_air = controller.state() != core::PlaybackState::stopped && controller.current_item() &&
			    controller.current_item()->id == item->id;

	item_header_->setText(ui::text("PlayoutForge.Playlist.ItemHeader"));
	item_on_air_note_->setVisible(on_air);
	if (!item_title_edit_->hasFocus() || !item_title_edit_->isModified())
		item_title_edit_->setText(ui::from_utf8(item->title));
	item_image_duration_label_->setVisible(image);
	item_image_duration_spin_->setVisible(image);
	if (image && !item_image_duration_spin_->hasFocus()) {
		const QSignalBlocker block(item_image_duration_spin_);
		item_image_duration_spin_->setValue(static_cast<double>(item->image_duration_ms) / 1000.0);
	}

	const bool trimmable = media.kind == core::MediaKind::video || media.kind == core::MediaKind::audio;
	const bool trimmed = item->mark_in_ms > 0 || item->mark_out_ms.has_value();
	item_trim_label_->setVisible(trimmable);
	item_trim_value_->setVisible(trimmable);
	item_trim_row_->setVisible(trimmable);
	item_trim_value_->setText(
		trimmed ? ui::text("PlayoutForge.Manager.Prop.TrimRange")
				  .arg(item->mark_in_ms > 0 ? format_duration(item->mark_in_ms) : QString("0:00.0"),
				       item->mark_out_ms ? format_duration(*item->mark_out_ms)
							 : ui::text("PlayoutForge.Preview.End"),
				       format_duration(core::effective_duration_ms(media)))
			: ui::text("PlayoutForge.Preview.NoMarks"));
	const core::MediaAsset *asset = library_.find_by_path(item->path);
	item_library_marks_button_->setEnabled(
		asset && (asset->mark_in_ms != item->mark_in_ms || asset->mark_out_ms != item->mark_out_ms));
	item_reset_marks_button_->setEnabled(trimmed);

	item_duration_value_->setText(image ? QString::fromUtf8("—") : format_duration(media.metadata.duration_ms));
	QString status = status_text(media.status);
	if (!media.status_detail.empty())
		status += "\n" + ui::from_utf8(media.status_detail);
	item_status_value_->setText(status);
	item_path_value_->setText(ui::from_utf8(item->path));
}

void ManagerWindow::edit_item_title()
{
	const core::MediaItem *item = selected_item();
	if (!item)
		return;
	const std::string title = ui::to_utf8(item_title_edit_->text().trimmed());
	item_title_edit_->setModified(false);
	if (title.empty()) {
		item_title_edit_->setText(ui::from_utf8(item->title));
		return;
	}
	if (title == item->title)
		return;
	core::MediaItem edited = *item;
	edited.title = title;
	editor_->update_item(std::move(edited), ui::text("PlayoutForge.Edit.Title"));
}

void ManagerWindow::edit_item_image_duration()
{
	const core::MediaItem *item = selected_item();
	if (!item || core::media_kind_from_path(item->path) != core::MediaKind::image)
		return;
	const auto duration = static_cast<std::int64_t>(item_image_duration_spin_->value() * 1000.0 + 0.5);
	if (duration == item->image_duration_ms)
		return;
	core::MediaItem edited = *item;
	edited.image_duration_ms = duration;
	editor_->update_item(std::move(edited), ui::text("PlayoutForge.Edit.ImageDuration"));
}

void ManagerWindow::use_library_marks()
{
	const core::MediaItem *item = selected_item();
	const core::MediaAsset *asset = item ? library_.find_by_path(item->path) : nullptr;
	if (!asset)
		return;
	core::MediaItem edited = *item;
	edited.mark_in_ms = asset->mark_in_ms;
	edited.mark_out_ms = asset->mark_out_ms;
	editor_->update_item(std::move(edited), ui::text("PlayoutForge.Edit.Trim"));
}

void ManagerWindow::reset_item_marks()
{
	const core::MediaItem *item = selected_item();
	if (!item)
		return;
	core::MediaItem edited = *item;
	edited.mark_in_ms = 0;
	edited.mark_out_ms.reset();
	editor_->update_item(std::move(edited), ui::text("PlayoutForge.Edit.Trim"));
}

// ---------------------------------------------------------------------------
// Layout and feedback

void ManagerWindow::set_view_mode(int mode)
{
	if (mode != grid_mode)
		mode = table_mode;
	settings_->setValue("view_mode", mode);
	{
		const QSignalBlocker a(table_view_action_);
		const QSignalBlocker b(grid_view_action_);
		table_view_action_->setChecked(mode == table_mode);
		grid_view_action_->setChecked(mode == grid_mode);
	}
	view_stack_->setCurrentIndex(library_.size() == 0 ? empty_mode : mode);
}

void ManagerWindow::restore_layout()
{
	restoreGeometry(settings_->value("geometry").toByteArray());
	restoreState(settings_->value("state").toByteArray());
	main_splitter_->restoreState(settings_->value("main_splitter").toByteArray());
	content_splitter_->restoreState(settings_->value("content_splitter").toByteArray());
	side_splitter_->restoreState(settings_->value("side_splitter").toByteArray());
	table_view_->horizontalHeader()->restoreState(settings_->value("table_header").toByteArray());
	preview_panel_->set_scaling(static_cast<PreviewScaling>(
		settings_->value("scaling", static_cast<int>(PreviewScaling::fit)).toInt()));
	preview_panel_->set_volume_percent(settings_->value("volume", 100).toInt());
	preview_panel_->set_loop(settings_->value("loop", false).toBool());
	set_view_mode(settings_->value("view_mode", table_mode).toInt());
	editor_->restore_layout(*settings_);
	QTreeWidgetItem *content = navigation_->topLevelItem(0);
	const int page = std::clamp(settings_->value("page", library_page).toInt(), 0, content->childCount() - 1);
	navigation_->setCurrentItem(content->child(page));
	set_page(page);
}

void ManagerWindow::save_layout()
{
	settings_->setValue("geometry", saveGeometry());
	settings_->setValue("state", saveState());
	settings_->setValue("main_splitter", main_splitter_->saveState());
	settings_->setValue("content_splitter", content_splitter_->saveState());
	settings_->setValue("side_splitter", side_splitter_->saveState());
	settings_->setValue("table_header", table_view_->horizontalHeader()->saveState());
	settings_->setValue("scaling", static_cast<int>(preview_panel_->scaling()));
	settings_->setValue("volume", preview_panel_->volume_percent());
	settings_->setValue("loop", engine_->loop());
	settings_->setValue("page", page_stack_->currentIndex());
	editor_->save_layout(*settings_);
	settings_->sync();
}

void ManagerWindow::reset_layout()
{
	main_splitter_->setSizes({150, 1290});
	content_splitter_->setSizes({700, 590});
	side_splitter_->setSizes({430, 300});
	editor_->reset_layout();
	if (table_view_) {
		QHeaderView *header = table_view_->horizontalHeader();
		for (int i = 0; i < header->count(); ++i)
			header->moveSection(header->visualIndex(i), i);
		for (int i = 0; i < MediaLibraryModel::column_count; ++i)
			header->showSection(i);
		table_view_->setColumnWidth(MediaLibraryModel::name, 260);
	}
}

void ManagerWindow::show_message(const QString &message, bool error)
{
	if (error)
		QMessageBox::warning(this, ui::text("PlayoutForge.Manager.Title"), message);
	else
		statusBar()->showMessage(message, 6000);
}

void ManagerWindow::refresh_status()
{
	ui::update_undo_action(undo_action_, "PlayoutForge.Edit.Undo", playlist_.can_undo(), playlist_.undo_label());
	ui::update_undo_action(redo_action_, "PlayoutForge.Edit.Redo", playlist_.can_redo(), playlist_.redo_label());
	const bool playlist = on_playlist_page();
	remove_action_->setText(ui::text(playlist ? "PlayoutForge.Manager.Action.RemoveFromPlaylist"
						  : "PlayoutForge.Manager.Action.Remove"));
	duplicate_action_->setEnabled(playlist && !editor_->selected_ids().empty());
	move_up_action_->setEnabled(playlist && editor_->can_move(-1));
	move_down_action_->setEnabled(playlist && editor_->can_move(1));
	for (QAction *action : {table_view_action_, grid_view_action_, duplicates_action_})
		action->setEnabled(!playlist);
	if (playlist) {
		count_label_->setText(editor_->summary());
		const bool has_items = !editor_->selected_ids().empty();
		for (QAction *action : {remove_action_, reinspect_action_, show_in_folder_action_})
			action->setEnabled(has_items);
		category_action_->setEnabled(false);
		relink_action_->setEnabled(false);
		add_to_playlist_action_->setEnabled(!editor_->selected_media_ids().empty());
		previous_action_->setEnabled(!playlist_.playlist().empty());
		next_action_->setEnabled(!playlist_.playlist().empty());
		return;
	}

	const int total = static_cast<int>(library_.size());
	const int shown = proxy_->rowCount();
	const int selected = static_cast<int>(selected_ids().size());
	QString text = shown == total ? ui::text("PlayoutForge.Manager.Count").arg(total)
				      : ui::text("PlayoutForge.Manager.CountFiltered").arg(shown).arg(total);
	if (selected > 0)
		text += " · " + ui::text("PlayoutForge.Manager.CountSelected").arg(selected);
	count_label_->setText(text);

	const int mode = settings_->value("view_mode", table_mode).toInt() == grid_mode ? grid_mode : table_mode;
	view_stack_->setCurrentIndex(total == 0 ? empty_mode : mode);

	const bool has_selection = selected > 0;
	for (QAction *action :
	     {remove_action_, category_action_, reinspect_action_, add_to_playlist_action_, show_in_folder_action_})
		action->setEnabled(has_selection);
	relink_action_->setEnabled(selected == 1);
	previous_action_->setEnabled(shown > 0);
	next_action_->setEnabled(shown > 0);
}

// ---------------------------------------------------------------------------
// Events

void ManagerWindow::closeEvent(QCloseEvent *event)
{
	// Closing the Manager only hides it. Preview playback is paused; the
	// on-air playlist and schedule are not affected.
	save_layout();
	if (engine_->state() == PreviewEngine::State::playing)
		engine_->pause();
	if (engine_->monitoring())
		(void)engine_->set_monitoring(false);
	save_timer_->stop();
	save_library();
	event->accept();
}

void ManagerWindow::dragEnterEvent(QDragEnterEvent *event)
{
	if (event->mimeData()->hasUrls() && event->source() == nullptr)
		event->acceptProposedAction();
}

void ManagerWindow::dropEvent(QDropEvent *event)
{
	QStringList paths;
	for (const QUrl &url : event->mimeData()->urls()) {
		if (url.isLocalFile())
			paths << url.toLocalFile();
	}
	if (paths.isEmpty())
		return;
	event->acceptProposedAction();
	add_paths(paths);
}

} // namespace playoutforge
