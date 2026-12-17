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

#include "media-inspector.hpp"

#include <playoutforge/core/logger.hpp>
#include <playoutforge/core/media_library.hpp>
#include <playoutforge/core/playlist.hpp>

#include <QMainWindow>

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

class QAbstractItemView;
class QAction;
class QComboBox;
class QDoubleSpinBox;
class QFileSystemWatcher;
class QFormLayout;
class QLabel;
class QLineEdit;
class QListView;
class QMenu;
class QPushButton;
class QSettings;
class QSplitter;
class QStackedWidget;
class QTableView;
class QTimer;
class QTreeWidget;

namespace playoutforge {

class MediaFilterProxy;
class MediaLibraryModel;
class PlaylistDocument;
class PlaylistEditor;
class PreviewEngine;
class PreviewPanel;

// The PlayoutForge Manager: a resizable window for work that does not fit in
// the compact dock. Its pages (Media Library and Playlist) share an isolated
// preview player and a properties panel. Closing it only hides it; nothing on
// air changes.
class ManagerWindow final : public QMainWindow {
	Q_OBJECT

public:
	// `playlist` must outlive the window.
	ManagerWindow(const core::Logger &logger, std::filesystem::path config_dir, PlaylistDocument &playlist,
		      QWidget *parent = nullptr);
	~ManagerWindow() override;

	void open();
	// Releases OBS objects. Call before OBS clears its sources.
	void shutdown() noexcept;

protected:
	void closeEvent(QCloseEvent *event) override;
	void dragEnterEvent(QDragEnterEvent *event) override;
	void dropEvent(QDropEvent *event) override;

private:
	enum Page { library_page = 0, playlist_page = 1 };

	// Construction
	void build_actions();
	void build_menus();
	QWidget *build_navigation();
	QWidget *build_library_page();
	QWidget *build_playlist_page();
	QWidget *build_properties();
	QWidget *build_item_properties();

	// Library
	void load_library();
	void schedule_save();
	void save_library();
	void import_files();
	void import_folder();
	void add_paths(const QStringList &paths);
	void add_files(const QStringList &files);
	void scan_folders(const QStringList &folders, bool report);
	void remove_selected();
	void relink_selected();
	void relink_missing_from_folder();
	void set_category_for_selected();
	void reinspect_selected();
	void add_selected_to_playlist();
	void show_in_folder();
	void watch_folder();
	void unwatch_folder(const QString &folder);
	void rebuild_watch_menu();
	void on_inspected(const InspectionResult &result);
	void refresh_duplicates();
	void apply_filter();
	void refresh_categories();
	void show_context_menu(const QPoint &position);

	// Selection and preview
	[[nodiscard]] QAbstractItemView *current_view() const;
	[[nodiscard]] std::vector<std::string> selected_ids() const;
	void on_selection_changed();
	void select_relative(int offset);
	void preview_asset(const std::string &id);
	core::Result<void> set_marks(std::int64_t in_ms, std::optional<std::int64_t> out_ms);
	void on_poster_captured(const QImage &frame, std::int64_t position_ms);
	void update_asset(core::MediaAsset asset, bool thumbnail_changed = false);

	// Properties
	void refresh_properties();
	void apply_title();
	void apply_category();
	void apply_image_duration();

	// Playlist page
	void set_page(int page);
	[[nodiscard]] bool on_playlist_page() const;
	// File details of a playlist item, with the marks and title of the item.
	core::MediaAsset describe_item(const core::MediaItem &item);
	[[nodiscard]] const core::MediaItem *selected_item() const;
	void preview_item(const core::MediaItem &item);
	void on_item_selection_changed();
	void on_playlist_refreshed();
	void show_item_context_menu(const QPoint &global_position);
	void refresh_item_properties();
	void edit_item_title();
	void edit_item_image_duration();
	void use_library_marks();
	void reset_item_marks();

	// Layout and feedback
	void set_view_mode(int mode);
	void restore_layout();
	void save_layout();
	void reset_layout();
	void show_message(const QString &message, bool error);
	void refresh_status();

	const core::Logger &logger_;
	std::filesystem::path config_dir_;
	PlaylistDocument &playlist_;
	core::MediaLibrary library_;
	bool shut_down_ = false;

	MediaInspector *inspector_ = nullptr;
	PreviewEngine *engine_ = nullptr;
	MediaLibraryModel *model_ = nullptr;
	MediaFilterProxy *proxy_ = nullptr;
	QSettings *settings_ = nullptr;
	QFileSystemWatcher *watcher_ = nullptr;
	QTimer *save_timer_ = nullptr;
	QTimer *duplicate_timer_ = nullptr;
	QTimer *watch_timer_ = nullptr;
	QStringList changed_folders_;

	QSplitter *main_splitter_ = nullptr;
	QSplitter *content_splitter_ = nullptr;
	QSplitter *side_splitter_ = nullptr;
	QTreeWidget *navigation_ = nullptr;
	QStackedWidget *page_stack_ = nullptr;
	QStackedWidget *properties_stack_ = nullptr;
	PlaylistEditor *editor_ = nullptr;
	// Details of playlist files that are not in the library, by path.
	std::map<std::string, core::MediaAsset> playlist_media_;
	QStackedWidget *view_stack_ = nullptr;
	QTableView *table_view_ = nullptr;
	QListView *grid_view_ = nullptr;
	QLabel *empty_label_ = nullptr;
	QLineEdit *search_edit_ = nullptr;
	QComboBox *kind_combo_ = nullptr;
	QComboBox *status_combo_ = nullptr;
	QComboBox *category_combo_ = nullptr;
	PreviewPanel *preview_panel_ = nullptr;

	// Properties inspector
	QWidget *properties_ = nullptr;
	QLabel *properties_header_ = nullptr;
	QWidget *properties_form_widget_ = nullptr;
	QLineEdit *title_edit_ = nullptr;
	QComboBox *category_edit_ = nullptr;
	QDoubleSpinBox *image_duration_spin_ = nullptr;
	QLabel *image_duration_label_ = nullptr;
	QLabel *path_value_ = nullptr;
	QLabel *type_value_ = nullptr;
	QLabel *status_value_ = nullptr;
	QLabel *duration_value_ = nullptr;
	QLabel *trim_value_ = nullptr;
	QLabel *video_value_ = nullptr;
	QLabel *audio_value_ = nullptr;
	QLabel *file_value_ = nullptr;
	QLabel *poster_value_ = nullptr;

	// Playlist item properties
	QLabel *item_header_ = nullptr;
	QWidget *item_form_widget_ = nullptr;
	QLabel *item_on_air_note_ = nullptr;
	QLineEdit *item_title_edit_ = nullptr;
	QLabel *item_image_duration_label_ = nullptr;
	QDoubleSpinBox *item_image_duration_spin_ = nullptr;
	QLabel *item_trim_label_ = nullptr;
	QWidget *item_trim_row_ = nullptr;
	QLabel *item_trim_value_ = nullptr;
	QPushButton *item_library_marks_button_ = nullptr;
	QPushButton *item_reset_marks_button_ = nullptr;
	QLabel *item_duration_value_ = nullptr;
	QLabel *item_status_value_ = nullptr;
	QLabel *item_path_value_ = nullptr;

	QLabel *count_label_ = nullptr;
	QLabel *inspect_label_ = nullptr;

	// Actions
	QAction *import_files_action_ = nullptr;
	QAction *import_folder_action_ = nullptr;
	QAction *watch_folder_action_ = nullptr;
	QMenu *watched_menu_ = nullptr;
	QAction *close_action_ = nullptr;
	QAction *undo_action_ = nullptr;
	QAction *redo_action_ = nullptr;
	QAction *duplicate_action_ = nullptr;
	QAction *move_up_action_ = nullptr;
	QAction *move_down_action_ = nullptr;
	QAction *select_all_action_ = nullptr;
	QAction *remove_action_ = nullptr;
	QAction *relink_action_ = nullptr;
	QAction *relink_missing_action_ = nullptr;
	QAction *category_action_ = nullptr;
	QAction *reinspect_action_ = nullptr;
	QAction *add_to_playlist_action_ = nullptr;
	QAction *show_in_folder_action_ = nullptr;
	QAction *table_view_action_ = nullptr;
	QAction *grid_view_action_ = nullptr;
	QAction *duplicates_action_ = nullptr;
	QAction *floating_action_ = nullptr;
	QAction *fullscreen_action_ = nullptr;
	QAction *reset_layout_action_ = nullptr;
	QAction *play_action_ = nullptr;
	QAction *stop_action_ = nullptr;
	QAction *restart_action_ = nullptr;
	QAction *previous_action_ = nullptr;
	QAction *next_action_ = nullptr;
	QAction *step_back_action_ = nullptr;
	QAction *step_forward_action_ = nullptr;
	QAction *mark_in_action_ = nullptr;
	QAction *mark_out_action_ = nullptr;
	QAction *clear_marks_action_ = nullptr;
	QAction *loop_action_ = nullptr;
	QAction *listen_action_ = nullptr;
	QAction *poster_action_ = nullptr;
	QAction *help_action_ = nullptr;
	QAction *about_action_ = nullptr;
};

} // namespace playoutforge
