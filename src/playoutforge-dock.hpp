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

#include "obs-media-player.hpp"

#include <playoutforge/core/logger.hpp>
#include <playoutforge/core/media_library.hpp>
#include <playoutforge/core/playback_controller.hpp>
#include <playoutforge/core/schedule.hpp>
#include <playoutforge/core/settings.hpp>

#include <obs-frontend-api.h>

#include <QPointer>
#include <QWidget>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

class QAction;
class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTimer;
class QTreeWidget;

namespace playoutforge {

class ManagerWindow;
class PlaylistDocument;
class PlaylistView;
class StreamGuardian;

// The PlayoutForge dock: a status header with transport controls, and tabs
// for the playlist, the schedule and the Stream Guardian.
class PlayoutForgeDock final : public QWidget {
	Q_OBJECT

public:
	PlayoutForgeDock(const core::Logger &logger, std::filesystem::path config_dir);
	~PlayoutForgeDock() override;

private:
	enum class MessageKind { info, error };

	// UI construction
	void build_ui();
	QWidget *build_header();
	QWidget *build_playlist_tab();
	QWidget *build_schedule_tab();
	QWidget *build_guardian_tab();

	// OBS frontend events
	static void frontend_event(obs_frontend_event event, void *data);
	void on_frontend_event(obs_frontend_event event);
	void on_obs_loaded();
	void shutdown() noexcept;

	// Persistence
	void load_all();
	void load_playlist();
	void save_playlist();
	void save_schedule();
	void save_settings();
	void save_state();
	[[nodiscard]] std::filesystem::path config_file(const char *name) const;

	// Playlist editing
	void add_files(const QStringList &paths, int row);
	void on_add_clicked();
	void open_manager();
	void remove_selected();
	void move_selected(int offset);
	void sync_order_from_view();
	void clear_playlist();
	void import_m3u();
	void export_m3u();
	void show_playlist_menu(const QPoint &position);

	// Playback
	void play_row(int row);
	void on_play_clicked();
	void on_item_finished();
	void on_item_failed();
	void handle_result(const core::Result<void> &result);
	void switch_to_fallback_scene();

	// Schedule
	void tick();
	void execute(const core::ScheduleEvent &event);
	void add_event();
	void edit_event(const std::string &id);
	void delete_events(const std::vector<std::string> &ids);
	void set_event_enabled(const std::string &id, bool enabled);
	void commit_events(std::vector<core::ScheduleEvent> events);
	void show_schedule_menu(const QPoint &position);
	[[nodiscard]] std::vector<std::string> selected_event_ids() const;

	// Guardian
	void apply_settings_from_ui();
	void refresh_scene_choices();

	// Display
	void show_message(const QString &message, MessageKind kind);
	void refresh_list();
	void refresh_status();
	void refresh_schedule();
	void refresh_next_event();
	void refresh_guardian();
	void refresh_incidents();

	const core::Logger &logger_;
	std::filesystem::path config_dir_;
	ObsMediaPlayer player_;
	core::PlaybackController controller_;
	core::Scheduler scheduler_;
	core::Settings settings_;
	PlaylistDocument *document_ = nullptr;
	StreamGuardian *guardian_ = nullptr;
	QPointer<ManagerWindow> manager_;

	bool callback_registered_ = false;
	bool obs_loaded_ = false;
	bool shut_down_ = false;
	std::size_t failures_in_a_row_ = 0;
	int ticks_ = 0;
	std::optional<core::PlayoutState> last_saved_state_;
	// State saved by the previous session, used to resume playout.
	std::optional<core::PlayoutState> startup_state_;

	// Header
	QLabel *playout_badge_ = nullptr;
	QLabel *stream_badge_ = nullptr;
	QLabel *on_air_label_ = nullptr;
	QLabel *next_label_ = nullptr;
	QLabel *elapsed_label_ = nullptr;
	QLabel *remaining_label_ = nullptr;
	QProgressBar *progress_bar_ = nullptr;
	QLabel *next_event_label_ = nullptr;
	QPushButton *previous_button_ = nullptr;
	QPushButton *play_button_ = nullptr;
	QPushButton *pause_button_ = nullptr;
	QPushButton *stop_button_ = nullptr;
	QPushButton *next_button_ = nullptr;
	QLabel *message_label_ = nullptr;
	QTabWidget *tabs_ = nullptr;

	// Playlist tab
	PlaylistView *list_ = nullptr;
	QAction *undo_action_ = nullptr;
	QAction *redo_action_ = nullptr;
	QComboBox *repeat_combo_ = nullptr;
	QCheckBox *shuffle_check_ = nullptr;
	QLabel *count_label_ = nullptr;
	QPushButton *remove_button_ = nullptr;
	QPushButton *up_button_ = nullptr;
	QPushButton *down_button_ = nullptr;

	// Schedule tab
	QTreeWidget *schedule_tree_ = nullptr;
	QLabel *schedule_next_label_ = nullptr;
	QPushButton *edit_event_button_ = nullptr;
	QPushButton *delete_event_button_ = nullptr;

	// Guardian tab
	QCheckBox *resume_check_ = nullptr;
	QCheckBox *restart_check_ = nullptr;
	QSpinBox *attempts_spin_ = nullptr;
	QSpinBox *delay_spin_ = nullptr;
	QComboBox *fallback_combo_ = nullptr;
	QLabel *guardian_status_label_ = nullptr;
	QPushButton *cancel_retry_button_ = nullptr;
	QListWidget *incidents_list_ = nullptr;

	QTimer *progress_timer_ = nullptr;
	QTimer *tick_timer_ = nullptr;
	QTimer *message_timer_ = nullptr;
};

// Registers the PlayoutForge dock with the OBS main window.
// OBS takes ownership of the dock widget and destroys it together with the
// main window (before modules are unloaded), so there is no matching
// unregister call at module unload.
bool register_dock(const core::Logger &logger);

} // namespace playoutforge
