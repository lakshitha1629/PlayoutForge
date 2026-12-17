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

#include "playoutforge-dock.hpp"

#include "manager-window.hpp"
#include "obs-actions.hpp"
#include "playlist-document.hpp"
#include "playlist-view.hpp"
#include "schedule-dialog.hpp"
#include "stream-guardian.hpp"
#include "ui-helpers.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <plugin-support.h>

#include <playoutforge/core/playlist_storage.hpp>

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyle>
#include <QTabWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <climits>
#include <exception>
#include <set>
#include <string>
#include <system_error>

namespace playoutforge {

namespace {

using namespace std::chrono;

constexpr const char *dock_id = "playoutforge-dock";
constexpr const char *log_component = "dock";
constexpr int progress_interval_ms = 250;
constexpr int tick_interval_ms = 1000;
constexpr int state_save_every_ticks = 5;
constexpr int info_message_ms = 4000;
constexpr int error_message_ms = 10000;
constexpr std::int64_t min_resume_position_ms = 2000;

const std::chrono::time_zone *local_zone()
{
	try {
		return std::chrono::current_zone();
	} catch (const std::exception &) {
		return std::chrono::locate_zone("UTC");
	}
}

sys_seconds now_seconds()
{
	return floor<seconds>(system_clock::now());
}

QString format_when(sys_seconds when)
{
	const QDateTime local = QDateTime::fromSecsSinceEpoch(when.time_since_epoch().count());
	const QString time = local.toString("HH:mm:ss");
	const QDate today = QDate::currentDate();
	if (local.date() == today)
		return ui::text("PlayoutForge.Schedule.Today").arg(time);
	if (local.date() == today.addDays(1))
		return ui::text("PlayoutForge.Schedule.Tomorrow").arg(time);
	return QLocale().toString(local.date(), "ddd d MMM") + " " + time;
}

// Plain status text; colour is only used for states that need attention.
void set_state_text(QLabel *label, const QString &text, const char *colour)
{
	label->setText(text);
	label->setStyleSheet(colour ? QString("color: %1;").arg(colour) : QString());
}

bool is_url(const std::string &path)
{
	return path.find("://") != std::string::npos;
}

bool file_exists(const std::string &path)
{
	std::error_code ec;
	return std::filesystem::is_regular_file(std::filesystem::path(std::u8string(path.begin(), path.end())), ec);
}

QPushButton *make_button(const QString &label, const char *tooltip_key, QWidget *parent)
{
	auto *button = new QPushButton(label, parent);
	button->setToolTip(ui::text(tooltip_key));
	button->setAccessibleName(ui::text(tooltip_key));
	return button;
}

// Icon-only button using the style's standard icons, which render reliably
// with every OBS theme (unlike Unicode media symbols, which fall back to
// colour emoji on Windows).
QPushButton *make_icon_button(QStyle::StandardPixmap icon, const char *tooltip_key, QWidget *parent)
{
	auto *button = make_button(QString(), tooltip_key, parent);
	button->setIcon(parent->style()->standardIcon(icon));
	return button;
}

QPushButton *make_transport_button(QStyle::StandardPixmap icon, const char *tooltip_key, QWidget *parent)
{
	auto *button = make_icon_button(icon, tooltip_key, parent);
	button->setIconSize(QSize(18, 18));
	button->setMinimumHeight(30);
	button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	return button;
}

QLabel *make_hint(const QString &text, QWidget *parent)
{
	auto *label = new QLabel(text, parent);
	label->setWordWrap(true);
	label->setStyleSheet(QString("color: %1;").arg(ui::colour_muted));
	return label;
}

core::ScheduleEvent new_event_template()
{
	const QDateTime start = QDateTime::currentDateTime().addSecs(5 * 60);
	core::ScheduleEvent event;
	event.id = core::generate_id();
	event.date = year_month_day{year{start.date().year()}, month{static_cast<unsigned>(start.date().month())},
				    day{static_cast<unsigned>(start.date().day())}};
	event.time_of_day = hours(start.time().hour()) + minutes(start.time().minute());
	event.weekdays = core::weekday_bit(Monday) | core::weekday_bit(Tuesday) | core::weekday_bit(Wednesday) |
			 core::weekday_bit(Thursday) | core::weekday_bit(Friday);
	return event;
}

} // namespace

PlayoutForgeDock::PlayoutForgeDock(const core::Logger &logger, std::filesystem::path config_dir)
	: logger_(logger),
	  config_dir_(std::move(config_dir)),
	  player_(logger),
	  controller_(player_),
	  scheduler_(local_zone())
{
	guardian_ = new StreamGuardian(logger_, this);
	document_ = new PlaylistDocument(controller_, this);
	build_ui();
	load_all();

	connect(&player_, &ObsMediaPlayer::finished, this, &PlayoutForgeDock::on_item_finished);
	connect(&player_, &ObsMediaPlayer::failed, this, &PlayoutForgeDock::on_item_failed);
	connect(document_, &PlaylistDocument::changed, this, [this] {
		save_playlist();
		refresh_list();
		refresh_status();
	});

	connect(guardian_, &StreamGuardian::incidents_changed, this, &PlayoutForgeDock::refresh_incidents);
	connect(guardian_, &StreamGuardian::status_changed, this, &PlayoutForgeDock::refresh_guardian);

	progress_timer_ = new QTimer(this);
	connect(progress_timer_, &QTimer::timeout, this, &PlayoutForgeDock::refresh_status);
	progress_timer_->start(progress_interval_ms);

	tick_timer_ = new QTimer(this);
	connect(tick_timer_, &QTimer::timeout, this, &PlayoutForgeDock::tick);
	tick_timer_->start(tick_interval_ms);

	obs_frontend_add_event_callback(frontend_event, this);
	callback_registered_ = true;

	if (auto *action = static_cast<QAction *>(
		    obs_frontend_add_tools_menu_qaction(obs_module_text("PlayoutForge.Tools.Manager"))))
		connect(action, &QAction::triggered, this, &PlayoutForgeDock::open_manager);

	refresh_list();
	refresh_status();
	refresh_schedule();
	refresh_guardian();
	refresh_incidents();
}

PlayoutForgeDock::~PlayoutForgeDock()
{
	shutdown();
	// The Manager calls back into this dock, so it must not outlive it.
	delete manager_.data();
	if (callback_registered_)
		obs_frontend_remove_event_callback(frontend_event, this);
}

// ---------------------------------------------------------------------------
// UI construction

void PlayoutForgeDock::build_ui()
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(6, 6, 6, 6);
	layout->addWidget(build_header());

	message_label_ = new QLabel(this);
	message_label_->setWordWrap(true);
	message_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
	message_label_->hide();
	layout->addWidget(message_label_);

	message_timer_ = new QTimer(this);
	message_timer_->setSingleShot(true);
	connect(message_timer_, &QTimer::timeout, message_label_, &QLabel::hide);

	tabs_ = new QTabWidget(this);
	tabs_->setDocumentMode(true);
	tabs_->addTab(build_playlist_tab(), ui::text("PlayoutForge.Tab.Playlist"));
	tabs_->addTab(build_schedule_tab(), ui::text("PlayoutForge.Tab.Schedule"));
	tabs_->addTab(build_guardian_tab(), ui::text("PlayoutForge.Tab.Guardian"));
	layout->addWidget(tabs_, 1);
}

QWidget *PlayoutForgeDock::build_header()
{
	auto *header = new QWidget(this);
	auto *layout = new QVBoxLayout(header);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(4);

	auto *badges = new QHBoxLayout();
	playout_badge_ = new QLabel(header);
	stream_badge_ = new QLabel(header);
	stream_badge_->setToolTip(ui::text("PlayoutForge.Header.Stream.Tip"));
	playout_badge_->setToolTip(ui::text("PlayoutForge.Header.Playout.Tip"));
	badges->addWidget(playout_badge_);
	badges->addSpacing(12);
	badges->addWidget(stream_badge_);
	badges->addStretch();
	auto *manager_button = new QPushButton(ui::text("PlayoutForge.Dock.Manager"), header);
	manager_button->setToolTip(ui::text("PlayoutForge.Dock.Manager.Tip").arg(QString::fromUtf8(PLUGIN_VERSION)));
	connect(manager_button, &QPushButton::clicked, this, &PlayoutForgeDock::open_manager);
	badges->addWidget(manager_button);
	layout->addLayout(badges);

	on_air_label_ = new QLabel(header);
	QFont on_air_font = on_air_label_->font();
	on_air_font.setPointSizeF(on_air_font.pointSizeF() * 1.15);
	on_air_font.setBold(true);
	on_air_label_->setFont(on_air_font);
	on_air_label_->setTextFormat(Qt::PlainText);
	on_air_label_->setMinimumWidth(1);
	layout->addWidget(on_air_label_);

	progress_bar_ = new QProgressBar(header);
	progress_bar_->setTextVisible(false);
	progress_bar_->setFixedHeight(6);
	progress_bar_->setStyleSheet(QString("QProgressBar { border: none; background: %1; border-radius: 3px; }"
					     "QProgressBar::chunk { background: %2; border-radius: 3px; }")
					     .arg(ui::colour_surface, ui::colour_primary));
	layout->addWidget(progress_bar_);

	auto *times = new QHBoxLayout();
	elapsed_label_ = new QLabel(header);
	remaining_label_ = new QLabel(header);
	remaining_label_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	remaining_label_->setToolTip(ui::text("PlayoutForge.Header.Remaining.Tip"));
	QFont mono = elapsed_label_->font();
	mono.setStyleHint(QFont::Monospace);
	mono.setFamilies({"Cascadia Mono", "Consolas", "Courier New"});
	elapsed_label_->setFont(mono);
	remaining_label_->setFont(mono);
	times->addWidget(elapsed_label_);
	times->addStretch();
	times->addWidget(remaining_label_);
	layout->addLayout(times);

	next_label_ = new QLabel(header);
	next_label_->setTextFormat(Qt::PlainText);
	next_label_->setMinimumWidth(1);
	layout->addWidget(next_label_);

	auto *transport = new QHBoxLayout();
	transport->setSpacing(4);
	previous_button_ =
		make_transport_button(QStyle::SP_MediaSkipBackward, "PlayoutForge.Dock.Previous.Tip", header);
	play_button_ = make_transport_button(QStyle::SP_MediaPlay, "PlayoutForge.Dock.Play.Tip", header);
	pause_button_ = make_transport_button(QStyle::SP_MediaPause, "PlayoutForge.Dock.Pause.Tip", header);
	stop_button_ = make_transport_button(QStyle::SP_MediaStop, "PlayoutForge.Dock.Stop.Tip", header);
	next_button_ = make_transport_button(QStyle::SP_MediaSkipForward, "PlayoutForge.Dock.Next.Tip", header);
	for (QPushButton *button : {previous_button_, play_button_, pause_button_, stop_button_, next_button_})
		transport->addWidget(button);
	layout->addLayout(transport);

	next_event_label_ = new QLabel(header);
	next_event_label_->setTextFormat(Qt::PlainText);
	next_event_label_->setStyleSheet(QString("color: %1;").arg(ui::colour_muted));
	next_event_label_->setMinimumWidth(1);
	next_event_label_->setCursor(Qt::PointingHandCursor);
	next_event_label_->setToolTip(ui::text("PlayoutForge.Header.NextEvent.Tip"));
	layout->addWidget(next_event_label_);

	connect(play_button_, &QPushButton::clicked, this, &PlayoutForgeDock::on_play_clicked);
	connect(pause_button_, &QPushButton::clicked, this, [this] {
		controller_.pause();
		save_state();
		refresh_list();
		refresh_status();
	});
	connect(stop_button_, &QPushButton::clicked, this, [this] {
		controller_.stop();
		save_state();
		refresh_list();
		refresh_status();
	});
	connect(previous_button_, &QPushButton::clicked, this, [this] { handle_result(controller_.previous()); });
	connect(next_button_, &QPushButton::clicked, this, [this] { handle_result(controller_.next()); });

	return header;
}

QWidget *PlayoutForgeDock::build_playlist_tab()
{
	auto *page = new QWidget(this);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 6, 0, 0);

	auto *options = new QHBoxLayout();
	options->addWidget(new QLabel(ui::text("PlayoutForge.Dock.Repeat"), page));
	repeat_combo_ = new QComboBox(page);
	repeat_combo_->addItem(ui::text("PlayoutForge.Dock.Repeat.Off"), static_cast<int>(core::RepeatMode::off));
	repeat_combo_->addItem(ui::text("PlayoutForge.Dock.Repeat.All"), static_cast<int>(core::RepeatMode::all));
	repeat_combo_->addItem(ui::text("PlayoutForge.Dock.Repeat.One"), static_cast<int>(core::RepeatMode::one));
	repeat_combo_->setToolTip(ui::text("PlayoutForge.Dock.Repeat.Tip"));
	options->addWidget(repeat_combo_);
	shuffle_check_ = new QCheckBox(ui::text("PlayoutForge.Dock.Shuffle"), page);
	shuffle_check_->setToolTip(ui::text("PlayoutForge.Dock.Shuffle.Tip"));
	options->addWidget(shuffle_check_);
	options->addStretch();
	count_label_ = new QLabel(page);
	count_label_->setStyleSheet(QString("color: %1;").arg(ui::colour_muted));
	options->addWidget(count_label_);
	layout->addLayout(options);

	list_ = new PlaylistView(page);
	list_->set_empty_hint(ui::text("PlayoutForge.Dock.EmptyHint"));
	list_->setToolTip(ui::text("PlayoutForge.Dock.List.Tip"));
	list_->setMinimumHeight(120);
	layout->addWidget(list_, 1);

	auto *edit_row = new QHBoxLayout();
	edit_row->setSpacing(4);
	auto *add_button = make_button(ui::text("PlayoutForge.Dock.Add"), "PlayoutForge.Dock.Add.Tip", page);
	remove_button_ = make_button(ui::text("PlayoutForge.Dock.Remove"), "PlayoutForge.Dock.Remove.Tip", page);
	up_button_ = make_icon_button(QStyle::SP_ArrowUp, "PlayoutForge.Dock.Up.Tip", page);
	down_button_ = make_icon_button(QStyle::SP_ArrowDown, "PlayoutForge.Dock.Down.Tip", page);
	up_button_->setMaximumWidth(36);
	down_button_->setMaximumWidth(36);

	auto *more_button = make_button(ui::text("PlayoutForge.Dock.More"), "PlayoutForge.Dock.More.Tip", page);
	auto *more_menu = new QMenu(more_button);
	undo_action_ = more_menu->addAction(QString(), document_, &PlaylistDocument::undo);
	redo_action_ = more_menu->addAction(QString(), document_, &PlaylistDocument::redo);
	more_menu->addSeparator();
	connect(more_menu, &QMenu::aboutToShow, this, [this] {
		ui::update_undo_action(undo_action_, "PlayoutForge.Edit.Undo", document_->can_undo(),
				       document_->undo_label());
		ui::update_undo_action(redo_action_, "PlayoutForge.Edit.Redo", document_->can_redo(),
				       document_->redo_label());
	});
	more_menu->addAction(ui::text("PlayoutForge.Dock.Import"), this, &PlayoutForgeDock::import_m3u);
	more_menu->addAction(ui::text("PlayoutForge.Dock.Export"), this, &PlayoutForgeDock::export_m3u);
	more_menu->addSeparator();
	more_menu->addAction(ui::text("PlayoutForge.Dock.Clear"), this, &PlayoutForgeDock::clear_playlist);
	more_button->setMenu(more_menu);

	edit_row->addWidget(add_button);
	edit_row->addWidget(remove_button_);
	edit_row->addWidget(up_button_);
	edit_row->addWidget(down_button_);
	edit_row->addStretch();
	edit_row->addWidget(more_button);
	layout->addLayout(edit_row);

	connect(repeat_combo_, &QComboBox::currentIndexChanged, this, [this](int) {
		controller_.set_repeat_mode(static_cast<core::RepeatMode>(repeat_combo_->currentData().toInt()));
		save_playlist();
		refresh_status();
	});
	connect(shuffle_check_, &QCheckBox::toggled, this, [this](bool enabled) {
		controller_.set_shuffle(enabled);
		save_playlist();
		refresh_status();
	});
	connect(list_, &QListWidget::itemDoubleClicked, this,
		[this](QListWidgetItem *item) { play_row(list_->row(item)); });
	connect(list_, &PlaylistView::play_requested, this, &PlayoutForgeDock::play_row);
	connect(list_, &PlaylistView::delete_requested, this, &PlayoutForgeDock::remove_selected);
	connect(list_, &PlaylistView::files_dropped, this, &PlayoutForgeDock::add_files);
	connect(list_, &PlaylistView::order_changed, this, &PlayoutForgeDock::sync_order_from_view);
	connect(list_, &QWidget::customContextMenuRequested, this, &PlayoutForgeDock::show_playlist_menu);
	connect(list_, &QListWidget::itemSelectionChanged, this, [this] {
		const bool has_selection = !list_->selectedItems().isEmpty();
		remove_button_->setEnabled(has_selection);
		up_button_->setEnabled(has_selection);
		down_button_->setEnabled(has_selection);
	});

	connect(add_button, &QPushButton::clicked, this, &PlayoutForgeDock::on_add_clicked);
	connect(remove_button_, &QPushButton::clicked, this, &PlayoutForgeDock::remove_selected);
	connect(up_button_, &QPushButton::clicked, this, [this] { move_selected(-1); });
	connect(down_button_, &QPushButton::clicked, this, [this] { move_selected(1); });

	remove_button_->setEnabled(false);
	up_button_->setEnabled(false);
	down_button_->setEnabled(false);
	return page;
}

QWidget *PlayoutForgeDock::build_schedule_tab()
{
	auto *page = new QWidget(this);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 6, 0, 0);

	schedule_next_label_ = new QLabel(page);
	schedule_next_label_->setWordWrap(true);
	layout->addWidget(schedule_next_label_);

	schedule_tree_ = new QTreeWidget(page);
	schedule_tree_->setColumnCount(4);
	schedule_tree_->setHeaderLabels(
		{ui::text("PlayoutForge.Schedule.Column.Next"), ui::text("PlayoutForge.Schedule.Column.Name"),
		 ui::text("PlayoutForge.Schedule.Column.Action"), ui::text("PlayoutForge.Schedule.Column.Repeat")});
	schedule_tree_->setRootIsDecorated(false);
	schedule_tree_->setAlternatingRowColors(true);
	schedule_tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
	schedule_tree_->setContextMenuPolicy(Qt::CustomContextMenu);
	schedule_tree_->header()->setStretchLastSection(true);
	schedule_tree_->setToolTip(ui::text("PlayoutForge.Schedule.List.Tip"));
	schedule_tree_->setMinimumHeight(120);
	layout->addWidget(schedule_tree_, 1);

	auto *buttons = new QHBoxLayout();
	auto *add_button = make_button(ui::text("PlayoutForge.Schedule.Add"), "PlayoutForge.Schedule.Add.Tip", page);
	edit_event_button_ =
		make_button(ui::text("PlayoutForge.Schedule.Edit"), "PlayoutForge.Schedule.Edit.Tip", page);
	delete_event_button_ =
		make_button(ui::text("PlayoutForge.Schedule.Delete"), "PlayoutForge.Schedule.Delete.Tip", page);
	buttons->addWidget(add_button);
	buttons->addWidget(edit_event_button_);
	buttons->addWidget(delete_event_button_);
	buttons->addStretch();
	layout->addLayout(buttons);

	const auto *zone = scheduler_.zone();
	const QString zone_name = zone ? QString::fromStdString(std::string(zone->name())) : QString("UTC");
	auto *schedule_hint = make_hint(ui::text("PlayoutForge.Schedule.Hint").arg(zone_name), page);
	schedule_hint->setToolTip(ui::text("PlayoutForge.Schedule.Hint.Tip"));
	layout->addWidget(schedule_hint);

	connect(add_button, &QPushButton::clicked, this, &PlayoutForgeDock::add_event);
	connect(edit_event_button_, &QPushButton::clicked, this, [this] {
		const auto ids = selected_event_ids();
		if (!ids.empty())
			edit_event(ids.front());
	});
	connect(delete_event_button_, &QPushButton::clicked, this, [this] { delete_events(selected_event_ids()); });
	connect(schedule_tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int) {
		edit_event(item->data(0, Qt::UserRole).toString().toStdString());
	});
	connect(schedule_tree_, &QTreeWidget::itemSelectionChanged, this, [this] {
		const auto count = schedule_tree_->selectedItems().size();
		edit_event_button_->setEnabled(count == 1);
		delete_event_button_->setEnabled(count > 0);
	});
	connect(schedule_tree_, &QWidget::customContextMenuRequested, this, &PlayoutForgeDock::show_schedule_menu);

	edit_event_button_->setEnabled(false);
	delete_event_button_->setEnabled(false);
	return page;
}

QWidget *PlayoutForgeDock::build_guardian_tab()
{
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);

	auto *page = new QWidget(scroll);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 6, 0, 0);

	auto *playout_group = new QGroupBox(ui::text("PlayoutForge.Guardian.Playout"), page);
	auto *playout_layout = new QVBoxLayout(playout_group);
	resume_check_ = new QCheckBox(ui::text("PlayoutForge.Guardian.Resume"), playout_group);
	resume_check_->setToolTip(ui::text("PlayoutForge.Guardian.Resume.Tip"));
	playout_layout->addWidget(resume_check_);
	auto *fallback_form = new QFormLayout();
	fallback_combo_ = new QComboBox(playout_group);
	fallback_combo_->setToolTip(ui::text("PlayoutForge.Guardian.Fallback.Tip"));
	fallback_form->addRow(ui::text("PlayoutForge.Guardian.Fallback"), fallback_combo_);
	playout_layout->addLayout(fallback_form);
	layout->addWidget(playout_group);

	auto *stream_group = new QGroupBox(ui::text("PlayoutForge.Guardian.Stream"), page);
	auto *stream_layout = new QVBoxLayout(stream_group);
	restart_check_ = new QCheckBox(ui::text("PlayoutForge.Guardian.Restart"), stream_group);
	restart_check_->setToolTip(ui::text("PlayoutForge.Guardian.Restart.Tip"));
	stream_layout->addWidget(restart_check_);
	auto *retry_form = new QFormLayout();
	attempts_spin_ = new QSpinBox(stream_group);
	attempts_spin_->setRange(1, 50);
	delay_spin_ = new QSpinBox(stream_group);
	delay_spin_->setRange(1, 600);
	delay_spin_->setSuffix(ui::text("PlayoutForge.Guardian.SecondsSuffix"));
	retry_form->addRow(ui::text("PlayoutForge.Guardian.Attempts"), attempts_spin_);
	retry_form->addRow(ui::text("PlayoutForge.Guardian.Delay"), delay_spin_);
	stream_layout->addLayout(retry_form);
	stream_layout->addWidget(make_hint(ui::text("PlayoutForge.Guardian.Hint"), stream_group));

	auto *status_row = new QHBoxLayout();
	guardian_status_label_ = new QLabel(stream_group);
	guardian_status_label_->setWordWrap(true);
	cancel_retry_button_ = new QPushButton(ui::text("PlayoutForge.Guardian.CancelRetry"), stream_group);
	status_row->addWidget(guardian_status_label_, 1);
	status_row->addWidget(cancel_retry_button_);
	stream_layout->addLayout(status_row);
	layout->addWidget(stream_group);

	auto *incident_group = new QGroupBox(ui::text("PlayoutForge.Guardian.Incidents"), page);
	auto *incident_layout = new QVBoxLayout(incident_group);
	incidents_list_ = new QListWidget(incident_group);
	incidents_list_->setMinimumHeight(120);
	incidents_list_->setWordWrap(true);
	incident_layout->addWidget(incidents_list_, 1);
	auto *clear_incidents = new QPushButton(ui::text("PlayoutForge.Guardian.ClearIncidents"), incident_group);
	auto *incident_buttons = new QHBoxLayout();
	incident_buttons->addStretch();
	incident_buttons->addWidget(clear_incidents);
	incident_layout->addLayout(incident_buttons);
	layout->addWidget(incident_group, 1);

	scroll->setWidget(page);

	connect(resume_check_, &QCheckBox::toggled, this, &PlayoutForgeDock::apply_settings_from_ui);
	connect(restart_check_, &QCheckBox::toggled, this, &PlayoutForgeDock::apply_settings_from_ui);
	connect(attempts_spin_, &QSpinBox::valueChanged, this, &PlayoutForgeDock::apply_settings_from_ui);
	connect(delay_spin_, &QSpinBox::valueChanged, this, &PlayoutForgeDock::apply_settings_from_ui);
	connect(fallback_combo_, &QComboBox::currentIndexChanged, this, &PlayoutForgeDock::apply_settings_from_ui);
	connect(cancel_retry_button_, &QPushButton::clicked, guardian_, &StreamGuardian::cancel_retry);
	connect(clear_incidents, &QPushButton::clicked, guardian_, &StreamGuardian::clear_incidents);
	return scroll;
}

// ---------------------------------------------------------------------------
// OBS frontend events

void PlayoutForgeDock::frontend_event(obs_frontend_event event, void *data)
{
	// Exceptions must never propagate into OBS.
	try {
		static_cast<PlayoutForgeDock *>(data)->on_frontend_event(event);
	} catch (const std::exception &e) {
		obs_log(LOG_ERROR, "frontend event handler failed: %s", e.what());
	} catch (...) {
		obs_log(LOG_ERROR, "frontend event handler failed");
	}
}

void PlayoutForgeDock::on_frontend_event(obs_frontend_event event)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		on_obs_loaded();
		break;

	case OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED:
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		refresh_scene_choices();
		break;

	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING:
		// The player source belongs to the old collection and is about to go away.
		if (controller_.state() != core::PlaybackState::stopped) {
			controller_.stop();
			show_message(ui::text("PlayoutForge.Dock.StoppedForCollection"), MessageKind::info);
		}
		player_.release();
		refresh_list();
		refresh_status();
		break;

	case OBS_FRONTEND_EVENT_STREAMING_STARTING:
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
	case OBS_FRONTEND_EVENT_STREAMING_STOPPING:
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		guardian_->handle_frontend_event(event);
		refresh_status();
		break;

	case OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN:
		// Sent before OBS releases its scenes and sources.
		shutdown();
		break;

	case OBS_FRONTEND_EVENT_EXIT:
		// The frontend API is torn down right after this event.
		obs_frontend_remove_event_callback(frontend_event, this);
		callback_registered_ = false;
		break;

	default:
		break;
	}
}

void PlayoutForgeDock::on_obs_loaded()
{
	obs_loaded_ = true;
	refresh_scene_choices();

	if (!settings_.resume_on_startup)
		return;

	if (!startup_state_ || !startup_state_->playing || startup_state_->item_id.empty())
		return;
	const core::PlayoutState state = *startup_state_;

	if (!controller_.select(state.item_id)) {
		guardian_->add_incident(StreamGuardian::Severity::warning, ui::text("PlayoutForge.Resume.ItemGone"));
		return;
	}

	if (state.position_ms >= min_resume_position_ms)
		player_.resume_at(state.item_id, state.position_ms);
	const auto result = controller_.play();
	handle_result(result);
	if (!result)
		return;

	const core::MediaItem *item = controller_.current_item();
	const bool seek = item && item->id == state.item_id && state.position_ms >= min_resume_position_ms;
	guardian_->add_incident(StreamGuardian::Severity::info,
				ui::text("PlayoutForge.Resume.Resumed")
					.arg(item ? ui::from_utf8(item->title) : QString())
					.arg(ui::format_time(seek ? state.position_ms : 0)));
}

void PlayoutForgeDock::shutdown() noexcept
{
	if (shut_down_)
		return;
	shut_down_ = true;

	try {
		save_state();
	} catch (...) {
	}
	if (progress_timer_)
		progress_timer_->stop();
	if (tick_timer_)
		tick_timer_->stop();
	if (guardian_)
		guardian_->shutdown();
	if (manager_)
		manager_->shutdown();
	// Release the OBS source before OBS clears its scene data.
	player_.release();
}

// ---------------------------------------------------------------------------
// Persistence

std::filesystem::path PlayoutForgeDock::config_file(const char *name) const
{
	return config_dir_.empty() ? std::filesystem::path() : config_dir_ / name;
}

void PlayoutForgeDock::load_all()
{
	load_playlist();

	if (!config_dir_.empty()) {
		if (auto state = core::load_playout_state(config_file("state.json"))) {
			startup_state_ = state.value();
			last_saved_state_ = state.value();
			if (state.value().schedule_handled_until > 0)
				scheduler_.set_handled_until(
					core::sys_seconds(std::chrono::seconds(state.value().schedule_handled_until)));
		}

		auto settings = core::load_settings(config_file("settings.json"));
		if (settings)
			settings_ = settings.value();
		else if (settings.error().code != core::ErrorCode::not_found)
			logger_.logf(core::LogLevel::warning, log_component, "could not load settings: {}",
				     settings.error().message);

		auto events = core::load_schedule(config_file("schedule.json"));
		if (events) {
			scheduler_.set_events(std::move(events).value());
		} else if (events.error().code != core::ErrorCode::not_found) {
			std::filesystem::path backup = config_file("schedule.json");
			backup += ".corrupt";
			std::error_code ec;
			std::filesystem::rename(config_file("schedule.json"), backup, ec);
			logger_.logf(core::LogLevel::warning, log_component,
				     "could not load schedule ({}); moved it aside", events.error().message);
			show_message(ui::text("PlayoutForge.Schedule.LoadFailed"), MessageKind::error);
		}
	}

	guardian_->apply_settings(settings_);
	{
		const QSignalBlocker b1(resume_check_);
		const QSignalBlocker b2(restart_check_);
		const QSignalBlocker b3(attempts_spin_);
		const QSignalBlocker b4(delay_spin_);
		resume_check_->setChecked(settings_.resume_on_startup);
		restart_check_->setChecked(settings_.restart_stream_on_failure);
		attempts_spin_->setValue(settings_.restart_max_attempts);
		delay_spin_->setValue(settings_.restart_initial_delay_seconds);
	}
	refresh_scene_choices();
}

void PlayoutForgeDock::load_playlist()
{
	const std::filesystem::path file = config_file("playlist.json");
	const std::string default_name = ui::to_utf8(ui::text("PlayoutForge.Dock.DefaultPlaylist"));

	if (file.empty()) {
		controller_.set_playlist(core::Playlist(default_name));
	} else if (auto loaded = core::load_playlist(file)) {
		logger_.logf(core::LogLevel::info, log_component, "loaded playlist with {} items",
			     loaded.value().size());
		controller_.set_playlist(std::move(loaded).value());
	} else {
		if (loaded.error().code != core::ErrorCode::not_found) {
			// Keep the unreadable file for inspection instead of overwriting it.
			std::filesystem::path backup = file;
			backup += ".corrupt";
			std::error_code ec;
			std::filesystem::rename(file, backup, ec);
			logger_.logf(core::LogLevel::warning, log_component,
				     "could not load saved playlist ({}); moved it aside", loaded.error().message);
			show_message(ui::text("PlayoutForge.Dock.LoadFailed"), MessageKind::error);
		}
		controller_.set_playlist(core::Playlist(default_name));
	}

	const QSignalBlocker block_repeat(repeat_combo_);
	const QSignalBlocker block_shuffle(shuffle_check_);
	repeat_combo_->setCurrentIndex(repeat_combo_->findData(static_cast<int>(controller_.playlist().repeat_mode())));
	shuffle_check_->setChecked(controller_.playlist().shuffle());
}

void PlayoutForgeDock::save_playlist()
{
	const std::filesystem::path file = config_file("playlist.json");
	if (file.empty())
		return;
	if (auto saved = core::save_playlist(file, controller_.playlist()); !saved) {
		logger_.logf(core::LogLevel::error, log_component, "failed to save playlist: {}",
			     saved.error().message);
		show_message(ui::text("PlayoutForge.Dock.SaveFailed"), MessageKind::error);
	}
}

void PlayoutForgeDock::save_schedule()
{
	const std::filesystem::path file = config_file("schedule.json");
	if (file.empty())
		return;
	if (auto saved = core::save_schedule(file, scheduler_.events()); !saved) {
		logger_.logf(core::LogLevel::error, log_component, "failed to save schedule: {}",
			     saved.error().message);
		show_message(ui::text("PlayoutForge.Schedule.SaveFailed"), MessageKind::error);
	}
}

void PlayoutForgeDock::save_settings()
{
	const std::filesystem::path file = config_file("settings.json");
	if (file.empty())
		return;
	if (auto saved = core::save_settings(file, settings_); !saved)
		logger_.logf(core::LogLevel::error, log_component, "failed to save settings: {}",
			     saved.error().message);
}

void PlayoutForgeDock::save_state()
{
	const std::filesystem::path file = config_file("state.json");
	if (file.empty())
		return;

	core::PlayoutState state;
	if (const core::MediaItem *item = controller_.current_item()) {
		state.item_id = item->id;
		state.playing = controller_.state() != core::PlaybackState::stopped;
		if (state.playing) {
			if (const auto progress = player_.progress())
				state.position_ms = progress->file_position_ms;
		}
	}
	if (const auto handled = scheduler_.handled_until())
		state.schedule_handled_until = handled->time_since_epoch().count();
	if (last_saved_state_ == state)
		return;

	if (auto saved = core::save_playout_state(file, state); saved)
		last_saved_state_ = state;
	else
		logger_.logf(core::LogLevel::warning, log_component, "failed to save playout state: {}",
			     saved.error().message);
}

// ---------------------------------------------------------------------------
// Playlist editing

void PlayoutForgeDock::add_files(const QStringList &paths, int row)
{
	core::Playlist playlist = controller_.playlist();
	std::size_t insert_at = row < 0 ? playlist.size() : std::min<std::size_t>(row, playlist.size());
	std::set<std::string> added_ids;
	for (const QString &path : paths) {
		auto item = core::make_media_item(ui::to_utf8(path));
		if (!item)
			continue;
		const std::string id = item.value().id;
		if (playlist.insert(insert_at, std::move(item).value())) {
			++insert_at;
			added_ids.insert(id);
		}
	}
	if (added_ids.empty())
		return;

	logger_.logf(core::LogLevel::info, log_component, "added {} items", added_ids.size());
	document_->commit(std::move(playlist), ui::text("PlayoutForge.Edit.AddItems"));

	list_->clearSelection();
	for (int i = 0; i < list_->count(); ++i) {
		QListWidgetItem *entry = list_->item(i);
		if (added_ids.count(entry->data(Qt::UserRole).toString().toStdString()))
			entry->setSelected(true);
	}
	show_message(ui::text("PlayoutForge.Dock.Added").arg(added_ids.size()), MessageKind::info);
}

void PlayoutForgeDock::on_add_clicked()
{
	const QStringList paths = QFileDialog::getOpenFileNames(this, ui::text("PlayoutForge.Dock.Add.Title"),
								QString(), ui::text("PlayoutForge.Dock.MediaFilter"));
	add_files(paths, -1);
}

void PlayoutForgeDock::open_manager()
{
	if (shut_down_)
		return;
	if (config_dir_.empty()) {
		show_message(ui::text("PlayoutForge.Dock.NoConfigDir"), MessageKind::error);
		return;
	}
	if (!manager_) {
		auto *main_window = static_cast<QWidget *>(obs_frontend_get_main_window());
		manager_ = new ManagerWindow(logger_, config_dir_, *document_, main_window);
	}
	manager_->open();
}

void PlayoutForgeDock::remove_selected()
{
	std::vector<int> rows = list_->selected_rows();
	if (rows.empty())
		return;

	const int first = rows.front();
	core::Playlist playlist = controller_.playlist();
	// Remove from the end so earlier indices stay valid.
	for (auto it = rows.rbegin(); it != rows.rend(); ++it)
		(void)playlist.remove(static_cast<std::size_t>(*it));
	document_->commit(std::move(playlist), ui::text("PlayoutForge.Edit.RemoveItems"));

	if (list_->count() > 0)
		list_->setCurrentRow(std::min(first, list_->count() - 1));
}

void PlayoutForgeDock::move_selected(int offset)
{
	std::vector<int> rows = list_->selected_rows();
	if (rows.empty())
		return;
	if ((offset < 0 && rows.front() == 0) || (offset > 0 && rows.back() >= list_->count() - 1))
		return;

	core::Playlist playlist = controller_.playlist();
	std::vector<std::string> ids;
	for (int row : rows)
		ids.push_back(playlist.items()[static_cast<std::size_t>(row)].id);

	if (offset > 0)
		std::reverse(rows.begin(), rows.end());
	for (int row : rows)
		(void)playlist.move(static_cast<std::size_t>(row), static_cast<std::size_t>(row + offset));
	document_->commit(std::move(playlist), ui::text("PlayoutForge.Edit.MoveItems"));

	list_->clearSelection();
	for (int i = 0; i < list_->count(); ++i) {
		QListWidgetItem *entry = list_->item(i);
		const std::string id = entry->data(Qt::UserRole).toString().toStdString();
		if (std::find(ids.begin(), ids.end(), id) != ids.end()) {
			entry->setSelected(true);
			list_->setCurrentItem(entry, QItemSelectionModel::Select);
		}
	}
}

void PlayoutForgeDock::sync_order_from_view()
{
	const std::vector<std::string> ids = list_->item_ids();
	core::Playlist playlist = controller_.playlist();
	for (std::size_t target = 0; target < ids.size(); ++target) {
		const auto index = playlist.index_of(ids[target]);
		if (index && *index != target)
			(void)playlist.move(*index, target);
	}
	if (playlist != controller_.playlist())
		document_->commit(std::move(playlist), ui::text("PlayoutForge.Edit.MoveItems"));
	else
		refresh_list();
}

void PlayoutForgeDock::clear_playlist()
{
	if (controller_.playlist().empty())
		return;

	const auto answer =
		QMessageBox::question(this, ui::text("PlayoutForge.Dock.Clear.Title"),
				      ui::text("PlayoutForge.Dock.Clear.Confirm").arg(controller_.playlist().size()),
				      QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
	if (answer != QMessageBox::Yes)
		return;

	core::Playlist playlist = controller_.playlist();
	playlist.clear();
	document_->commit(std::move(playlist), ui::text("PlayoutForge.Edit.Clear"));
}

void PlayoutForgeDock::import_m3u()
{
	const QString file_name = QFileDialog::getOpenFileName(this, ui::text("PlayoutForge.Dock.Import.Title"),
							       QString(), ui::text("PlayoutForge.Dock.M3uFilter"));
	if (file_name.isEmpty())
		return;

	QFile file(file_name);
	constexpr qint64 max_m3u_size = 16 * 1024 * 1024;
	if (!file.open(QIODevice::ReadOnly) || file.size() > max_m3u_size) {
		show_message(ui::text("PlayoutForge.Dock.ImportFailed"), MessageKind::error);
		return;
	}

	const QByteArray data = file.readAll();
	auto imported = core::import_m3u(std::string_view(data.constData(), static_cast<std::size_t>(data.size())),
					 "import", ui::to_path(QFileInfo(file_name).absolutePath()));
	if (!imported) {
		logger_.logf(core::LogLevel::warning, log_component, "M3U import failed: {}", imported.error().message);
		show_message(ui::text("PlayoutForge.Dock.ImportFailed"), MessageKind::error);
		return;
	}

	core::Playlist playlist = controller_.playlist();
	std::size_t added = 0;
	for (const core::MediaItem &item : imported.value().items()) {
		if (playlist.add(item))
			++added;
	}
	logger_.logf(core::LogLevel::info, log_component, "imported {} items from M3U", added);
	document_->commit(std::move(playlist), ui::text("PlayoutForge.Edit.Import"));
	show_message(ui::text("PlayoutForge.Dock.Imported").arg(added), MessageKind::info);
}

void PlayoutForgeDock::export_m3u()
{
	QString file_name = QFileDialog::getSaveFileName(this, ui::text("PlayoutForge.Dock.Export.Title"), QString(),
							 ui::text("PlayoutForge.Dock.M3uFilter"));
	if (file_name.isEmpty())
		return;
	if (!file_name.endsWith(".m3u", Qt::CaseInsensitive) && !file_name.endsWith(".m3u8", Qt::CaseInsensitive))
		file_name += ".m3u8";

	QFile file(file_name);
	const std::string content = core::export_m3u(controller_.playlist());
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
	    file.write(content.data(), static_cast<qint64>(content.size())) != static_cast<qint64>(content.size())) {
		show_message(ui::text("PlayoutForge.Dock.ExportFailed"), MessageKind::error);
		return;
	}
	show_message(ui::text("PlayoutForge.Dock.Exported").arg(QFileInfo(file_name).fileName()), MessageKind::info);
}

void PlayoutForgeDock::show_playlist_menu(const QPoint &position)
{
	QListWidgetItem *entry = list_->itemAt(position);
	QMenu menu(this);
	if (entry) {
		const int row = list_->row(entry);
		const std::string path = controller_.playlist().items()[static_cast<std::size_t>(row)].path;
		menu.addAction(ui::text("PlayoutForge.Dock.Menu.PlayNow"), this, [this, row] { play_row(row); });
		QAction *reveal = menu.addAction(ui::text("PlayoutForge.Dock.Menu.ShowInFolder"), this, [path] {
			const QFileInfo info(ui::from_utf8(path));
			QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
		});
		reveal->setEnabled(!is_url(path));
		menu.addSeparator();
		menu.addAction(ui::text("PlayoutForge.Dock.Remove"), this, &PlayoutForgeDock::remove_selected);
		menu.addSeparator();
	}
	menu.addAction(ui::text("PlayoutForge.Dock.Add"), this, &PlayoutForgeDock::on_add_clicked);
	menu.exec(list_->viewport()->mapToGlobal(position));
}

// ---------------------------------------------------------------------------
// Playback

void PlayoutForgeDock::play_row(int row)
{
	if (row < 0 || row >= static_cast<int>(controller_.playlist().size()))
		return;
	handle_result(controller_.play_at(static_cast<std::size_t>(row)));
}

void PlayoutForgeDock::on_play_clicked()
{
	if (controller_.state() == core::PlaybackState::stopped) {
		const auto rows = list_->selected_rows();
		if (rows.size() == 1) {
			play_row(rows.front());
			return;
		}
	}
	handle_result(controller_.play());
}

void PlayoutForgeDock::on_item_finished()
{
	if (shut_down_)
		return;
	failures_in_a_row_ = 0;
	handle_result(controller_.on_media_ended());
	if (controller_.state() == core::PlaybackState::stopped)
		save_state();
}

void PlayoutForgeDock::on_item_failed()
{
	if (shut_down_)
		return;
	const core::MediaItem *item = controller_.current_item();
	const QString title = item ? ui::from_utf8(item->title) : QString();
	if (++failures_in_a_row_ >= controller_.playlist().size()) {
		// Nothing in the playlist can be opened: stop instead of cycling.
		failures_in_a_row_ = 0;
		controller_.stop();
		handle_result(core::make_error(core::ErrorCode::not_found,
					       ui::to_utf8(ui::text("PlayoutForge.Dock.NothingPlayable"))));
		return;
	}
	// Skip ahead even when repeating one item: it would only fail again.
	handle_result(controller_.next());
	show_message(ui::text("PlayoutForge.Dock.CannotOpen").arg(title), MessageKind::error);
}

void PlayoutForgeDock::handle_result(const core::Result<void> &result)
{
	if (!result) {
		show_message(ui::from_utf8(result.error().message), MessageKind::error);
		if (controller_.state() == core::PlaybackState::stopped && !controller_.playlist().empty())
			switch_to_fallback_scene();
	}
	save_state();
	refresh_list();
	refresh_status();
}

void PlayoutForgeDock::switch_to_fallback_scene()
{
	if (settings_.fallback_scene.empty())
		return;

	const QString scene = ui::from_utf8(settings_.fallback_scene);
	if (auto switched = obs_actions::switch_scene(settings_.fallback_scene); switched)
		guardian_->add_incident(StreamGuardian::Severity::warning,
					ui::text("PlayoutForge.Guardian.Incident.Fallback").arg(scene));
	else
		guardian_->add_incident(StreamGuardian::Severity::error,
					ui::text("PlayoutForge.Guardian.Incident.FallbackFailed")
						.arg(scene, ui::from_utf8(switched.error().message)));
}

// ---------------------------------------------------------------------------
// Schedule

void PlayoutForgeDock::tick()
{
	if (shut_down_)
		return;

	if (obs_loaded_) {
		const auto fired = scheduler_.poll(now_seconds());
		for (const core::FiredEvent &occurrence : fired)
			execute(occurrence.event);
		// Record immediately, so a restart cannot run these events again.
		if (!fired.empty())
			save_state();
	}

	if (++ticks_ % state_save_every_ticks == 0 && controller_.state() != core::PlaybackState::stopped)
		save_state();

	refresh_next_event();
	// Keep "next run" texts such as "Today"/"Tomorrow" current.
	constexpr int schedule_refresh_ticks = 60;
	if (ticks_ % schedule_refresh_ticks == 0)
		refresh_schedule();
	if (guardian_->retry_pending())
		refresh_guardian();
}

void PlayoutForgeDock::execute(const core::ScheduleEvent &event)
{
	const QString name = ui::from_utf8(event.name);
	guardian_->add_incident(StreamGuardian::Severity::info,
				ui::text("PlayoutForge.Schedule.Incident.Run").arg(name, describe(event.action)));

	switch (event.action) {
	case core::ScheduleAction::start_playlist:
		if (controller_.playlist().empty()) {
			guardian_->add_incident(StreamGuardian::Severity::warning,
						ui::text("PlayoutForge.Schedule.Incident.EmptyPlaylist").arg(name));
		} else {
			handle_result(controller_.play());
		}
		break;
	case core::ScheduleAction::stop_playback:
		controller_.stop();
		save_state();
		break;
	case core::ScheduleAction::start_streaming:
		obs_actions::start_streaming();
		break;
	case core::ScheduleAction::stop_streaming:
		obs_actions::stop_streaming();
		break;
	case core::ScheduleAction::switch_scene:
		if (auto switched = obs_actions::switch_scene(event.scene_name); !switched)
			guardian_->add_incident(StreamGuardian::Severity::error,
						ui::text("PlayoutForge.Schedule.Incident.Failed")
							.arg(name, ui::from_utf8(switched.error().message)));
		break;
	}

	show_message(ui::text("PlayoutForge.Schedule.Ran").arg(name), MessageKind::info);
	refresh_list();
	refresh_status();
	refresh_schedule();
}

std::vector<std::string> PlayoutForgeDock::selected_event_ids() const
{
	std::vector<std::string> ids;
	for (const QTreeWidgetItem *item : schedule_tree_->selectedItems())
		ids.push_back(item->data(0, Qt::UserRole).toString().toStdString());
	return ids;
}

void PlayoutForgeDock::commit_events(std::vector<core::ScheduleEvent> events)
{
	scheduler_.set_events(std::move(events));
	save_schedule();
	refresh_schedule();
	refresh_next_event();
}

void PlayoutForgeDock::add_event()
{
	ScheduleDialog dialog(new_event_template(), obs_actions::scene_names(), this);
	if (dialog.exec() != QDialog::Accepted)
		return;

	core::ScheduleEvent event = dialog.event();
	const QString name = ui::from_utf8(event.name);
	std::vector<core::ScheduleEvent> events = scheduler_.events();
	events.push_back(std::move(event));
	commit_events(std::move(events));
	show_message(ui::text("PlayoutForge.Schedule.Added").arg(name), MessageKind::info);
}

void PlayoutForgeDock::edit_event(const std::string &id)
{
	std::vector<core::ScheduleEvent> events = scheduler_.events();
	auto it = std::find_if(events.begin(), events.end(), [&](const auto &e) { return e.id == id; });
	if (it == events.end())
		return;

	ScheduleDialog dialog(*it, obs_actions::scene_names(), this);
	if (dialog.exec() != QDialog::Accepted)
		return;
	*it = dialog.event();
	commit_events(std::move(events));
}

void PlayoutForgeDock::delete_events(const std::vector<std::string> &ids)
{
	if (ids.empty())
		return;

	const auto answer = QMessageBox::question(this, ui::text("PlayoutForge.Schedule.Delete.Title"),
						  ui::text("PlayoutForge.Schedule.Delete.Confirm").arg(ids.size()),
						  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
	if (answer != QMessageBox::Yes)
		return;

	std::vector<core::ScheduleEvent> events = scheduler_.events();
	std::erase_if(events, [&](const core::ScheduleEvent &e) {
		return std::find(ids.begin(), ids.end(), e.id) != ids.end();
	});
	commit_events(std::move(events));
}

void PlayoutForgeDock::set_event_enabled(const std::string &id, bool enabled)
{
	std::vector<core::ScheduleEvent> events = scheduler_.events();
	for (core::ScheduleEvent &event : events) {
		if (event.id == id)
			event.enabled = enabled;
	}
	commit_events(std::move(events));
}

void PlayoutForgeDock::show_schedule_menu(const QPoint &position)
{
	QTreeWidgetItem *item = schedule_tree_->itemAt(position);
	QMenu menu(this);
	if (item) {
		const std::string id = item->data(0, Qt::UserRole).toString().toStdString();
		const auto &events = scheduler_.events();
		auto it = std::find_if(events.begin(), events.end(), [&](const auto &e) { return e.id == id; });
		if (it != events.end()) {
			const core::ScheduleEvent event = *it;
			menu.addAction(ui::text("PlayoutForge.Schedule.Menu.RunNow"), this, [this, event] {
				if (obs_loaded_)
					execute(event);
			});
			menu.addAction(ui::text("PlayoutForge.Schedule.Edit"), this, [this, id] { edit_event(id); });
			menu.addAction(ui::text(event.enabled ? "PlayoutForge.Schedule.Menu.Disable"
							      : "PlayoutForge.Schedule.Menu.Enable"),
				       this, [this, id, enabled = !event.enabled] { set_event_enabled(id, enabled); });
			menu.addSeparator();
			menu.addAction(ui::text("PlayoutForge.Schedule.Delete"), this,
				       [this] { delete_events(selected_event_ids()); });
			menu.addSeparator();
		}
	}
	menu.addAction(ui::text("PlayoutForge.Schedule.Add"), this, &PlayoutForgeDock::add_event);
	menu.exec(schedule_tree_->viewport()->mapToGlobal(position));
}

// ---------------------------------------------------------------------------
// Guardian

void PlayoutForgeDock::apply_settings_from_ui()
{
	core::Settings settings = settings_;
	settings.resume_on_startup = resume_check_->isChecked();
	settings.restart_stream_on_failure = restart_check_->isChecked();
	settings.restart_max_attempts = attempts_spin_->value();
	settings.restart_initial_delay_seconds = delay_spin_->value();
	if (fallback_combo_->currentIndex() >= 0)
		settings.fallback_scene = ui::to_utf8(fallback_combo_->currentData().toString());
	settings = core::sanitized(std::move(settings));

	if (settings == settings_)
		return;
	settings_ = std::move(settings);
	guardian_->apply_settings(settings_);
	save_settings();
	refresh_guardian();
}

void PlayoutForgeDock::refresh_scene_choices()
{
	const QSignalBlocker block(fallback_combo_);
	fallback_combo_->clear();
	fallback_combo_->addItem(ui::text("PlayoutForge.Guardian.Fallback.None"), QString());

	bool found = settings_.fallback_scene.empty();
	if (obs_loaded_) {
		for (const std::string &scene : obs_actions::scene_names()) {
			fallback_combo_->addItem(ui::from_utf8(scene), ui::from_utf8(scene));
			found = found || scene == settings_.fallback_scene;
		}
	}
	if (!found) {
		// Keep a configured scene that is missing from this collection.
		const QString missing = ui::from_utf8(settings_.fallback_scene);
		fallback_combo_->addItem(ui::text("PlayoutForge.Guardian.Fallback.Missing").arg(missing), missing);
	}
	fallback_combo_->setCurrentIndex(
		std::max(0, fallback_combo_->findData(ui::from_utf8(settings_.fallback_scene))));
}

// ---------------------------------------------------------------------------
// Display

void PlayoutForgeDock::show_message(const QString &message, MessageKind kind)
{
	const bool error = kind == MessageKind::error;
	message_label_->setText(message);
	message_label_->setStyleSheet(QString("QLabel { color: %1; border: 1px solid %1; border-radius: 3px; "
					      "padding: 4px 6px; }")
					      .arg(error ? ui::colour_error : ui::colour_success));
	message_label_->show();
	message_timer_->start(error ? error_message_ms : info_message_ms);
}

void PlayoutForgeDock::refresh_list()
{
	std::set<std::string> selected_ids;
	for (const QListWidgetItem *entry : list_->selectedItems())
		selected_ids.insert(entry->data(Qt::UserRole).toString().toStdString());
	const QString current_id = list_->currentItem() ? list_->currentItem()->data(Qt::UserRole).toString()
							: QString();

	const auto current = controller_.current_index();
	const bool on_air = controller_.state() != core::PlaybackState::stopped;
	const auto upcoming = controller_.upcoming_index();
	const auto &items = controller_.playlist().items();

	const QSignalBlocker block(list_);
	list_->clear();
	for (std::size_t i = 0; i < items.size(); ++i) {
		const core::MediaItem &item = items[i];
		const bool is_current = on_air && current == i;
		const bool missing = !is_url(item.path) && !file_exists(item.path);

		QString marker = QString::fromUtf8("   ");
		if (is_current)
			marker = QString::fromUtf8(controller_.state() == core::PlaybackState::paused ? "⏸ " : "▶ ");
		else if (missing)
			marker = QString::fromUtf8("⚠ ");

		auto *entry = new QListWidgetItem(
			QString("%1%2. %3").arg(marker).arg(i + 1).arg(ui::from_utf8(item.title)), list_);
		entry->setData(Qt::UserRole, ui::from_utf8(item.id));
		entry->setFlags(entry->flags() | Qt::ItemIsDragEnabled);

		QString tooltip = ui::from_utf8(item.path);
		if (missing) {
			tooltip = ui::text("PlayoutForge.Dock.Missing").arg(tooltip);
			entry->setForeground(QColor(ui::colour_warning));
		} else if (is_current) {
			entry->setForeground(QColor(ui::colour_primary));
		} else if (upcoming == i && on_air) {
			tooltip = ui::text("PlayoutForge.Dock.UpNextTip").arg(tooltip);
		}
		entry->setToolTip(tooltip);

		if (is_current) {
			QFont font = entry->font();
			font.setBold(true);
			entry->setFont(font);
		}
		if (selected_ids.count(item.id))
			entry->setSelected(true);
		if (!current_id.isEmpty() && entry->data(Qt::UserRole).toString() == current_id)
			list_->setCurrentItem(entry, QItemSelectionModel::NoUpdate);
	}

	const bool has_selection = !selected_ids.empty() && !list_->selectedItems().isEmpty();
	remove_button_->setEnabled(has_selection);
	up_button_->setEnabled(has_selection);
	down_button_->setEnabled(has_selection);

	count_label_->setText(ui::text(items.size() == 1 ? "PlayoutForge.Dock.CountOne" : "PlayoutForge.Dock.Count")
				      .arg(items.size()));
	document_->notify_playback();
}

void PlayoutForgeDock::refresh_status()
{
	if (shut_down_)
		return;

	const core::PlaybackState state = controller_.state();
	switch (state) {
	case core::PlaybackState::playing:
		set_state_text(playout_badge_, ui::text("PlayoutForge.Header.Playing"), ui::colour_success);
		break;
	case core::PlaybackState::paused:
		set_state_text(playout_badge_, ui::text("PlayoutForge.Header.Paused"), ui::colour_warning);
		break;
	case core::PlaybackState::stopped:
		set_state_text(playout_badge_, ui::text("PlayoutForge.Header.Stopped"), nullptr);
		break;
	}

	if (obs_actions::streaming_active())
		set_state_text(stream_badge_, ui::text("PlayoutForge.Header.Live"), ui::colour_error);
	else if (guardian_->status_severity() != StreamGuardian::Severity::info)
		set_state_text(stream_badge_, ui::text("PlayoutForge.Header.Recovering"), ui::colour_warning);
	else
		set_state_text(stream_badge_, ui::text("PlayoutForge.Header.Offline"), nullptr);

	const core::MediaItem *current = state != core::PlaybackState::stopped ? controller_.current_item() : nullptr;
	const QString title = current ? ui::from_utf8(current->title) : ui::text("PlayoutForge.Header.NothingOnAir");
	on_air_label_->setText(
		on_air_label_->fontMetrics().elidedText(title, Qt::ElideRight, std::max(on_air_label_->width(), 80)));
	on_air_label_->setToolTip(current ? ui::from_utf8(current->path) : QString());

	const auto upcoming = controller_.upcoming_index();
	const QString next_title = upcoming ? ui::from_utf8(controller_.playlist().items()[*upcoming].title)
					    : ui::text("PlayoutForge.Dock.None");
	next_label_->setText(ui::text("PlayoutForge.Header.UpNext").arg(next_title));
	// Open the next item ahead of time, so that it follows without a gap.
	if (state != core::PlaybackState::stopped)
		player_.prepare(upcoming ? &controller_.playlist().items()[*upcoming] : nullptr);

	const auto progress = current ? player_.progress() : std::nullopt;
	if (progress) {
		const std::int64_t position = std::min(progress->position_ms, progress->duration_ms);
		progress_bar_->setRange(0, static_cast<int>(std::min<std::int64_t>(progress->duration_ms, INT_MAX)));
		progress_bar_->setValue(static_cast<int>(std::min<std::int64_t>(position, INT_MAX)));
		elapsed_label_->setText(ui::format_time(position) + " / " + ui::format_time(progress->duration_ms));
		remaining_label_->setText(QString::fromUtf8("−") + ui::format_time(progress->duration_ms - position));
	} else {
		progress_bar_->setRange(0, 1);
		progress_bar_->setValue(0);
		elapsed_label_->setText(current ? ui::text("PlayoutForge.Header.Loading") : QString("--:-- / --:--"));
		remaining_label_->clear();
	}

	const bool has_items = !controller_.playlist().empty();
	play_button_->setEnabled(state != core::PlaybackState::playing && has_items);
	pause_button_->setEnabled(state == core::PlaybackState::playing);
	stop_button_->setEnabled(state != core::PlaybackState::stopped);
	previous_button_->setEnabled(state != core::PlaybackState::stopped && has_items);
	next_button_->setEnabled(state != core::PlaybackState::stopped && has_items);
}

void PlayoutForgeDock::refresh_schedule()
{
	const std::string selected = selected_event_ids().empty() ? std::string() : selected_event_ids().front();
	const sys_seconds now = now_seconds();

	struct Row {
		const core::ScheduleEvent *event;
		std::optional<sys_seconds> next;
	};
	std::vector<Row> rows;
	for (const core::ScheduleEvent &event : scheduler_.events())
		rows.push_back({&event, event.enabled ? scheduler_.next_occurrence(event, now) : std::nullopt});
	// Upcoming first (soonest at the top), then finished or disabled events.
	std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
		if (a.next && b.next)
			return *a.next < *b.next;
		return a.next.has_value() && !b.next.has_value();
	});

	const QSignalBlocker block(schedule_tree_);
	schedule_tree_->clear();
	for (const Row &row : rows) {
		const core::ScheduleEvent &event = *row.event;
		QString next;
		if (!event.enabled)
			next = ui::text("PlayoutForge.Schedule.Disabled");
		else if (row.next)
			next = format_when(*row.next);
		else
			next = ui::text("PlayoutForge.Schedule.Done");

		QString action = describe(event.action);
		if (event.action == core::ScheduleAction::switch_scene)
			action += QString(": %1").arg(ui::from_utf8(event.scene_name));

		auto *item = new QTreeWidgetItem(schedule_tree_,
						 {next, ui::from_utf8(event.name), action, describe_recurrence(event)});
		item->setData(0, Qt::UserRole, ui::from_utf8(event.id));
		if (!row.next) {
			for (int column = 0; column < item->columnCount(); ++column)
				item->setForeground(column, QColor(ui::colour_muted));
		}
		if (event.id == selected)
			item->setSelected(true);
	}
	for (int column = 0; column < 3; ++column)
		schedule_tree_->resizeColumnToContents(column);

	edit_event_button_->setEnabled(schedule_tree_->selectedItems().size() == 1);
	delete_event_button_->setEnabled(!schedule_tree_->selectedItems().isEmpty());
	refresh_next_event();
}

void PlayoutForgeDock::refresh_next_event()
{
	const sys_seconds now = now_seconds();
	const auto next = scheduler_.next_due(now);
	QString summary;
	if (next) {
		summary = ui::text("PlayoutForge.Header.NextEvent")
				  .arg(ui::from_utf8(next->event.name),
				       ui::format_countdown((next->scheduled_time - now).count()));
	} else {
		summary = ui::text("PlayoutForge.Header.NoEvents");
	}
	next_event_label_->setText(summary);
	schedule_next_label_->setText(next ? ui::text("PlayoutForge.Schedule.NextAt")
						      .arg(ui::from_utf8(next->event.name).toHtmlEscaped(),
							   format_when(next->scheduled_time),
							   ui::format_countdown((next->scheduled_time - now).count()))
					   : ui::text("PlayoutForge.Schedule.Empty"));
}

void PlayoutForgeDock::refresh_guardian()
{
	guardian_status_label_->setText(guardian_->status_text());
	const char *colour = ui::colour_muted;
	switch (guardian_->status_severity()) {
	case StreamGuardian::Severity::warning:
		colour = ui::colour_warning;
		break;
	case StreamGuardian::Severity::error:
		colour = ui::colour_error;
		break;
	case StreamGuardian::Severity::info:
		colour = obs_actions::streaming_active() ? ui::colour_success : ui::colour_muted;
		break;
	}
	guardian_status_label_->setStyleSheet(QString("color: %1;").arg(colour));
	cancel_retry_button_->setVisible(guardian_->retry_pending() ||
					 guardian_->status_severity() == StreamGuardian::Severity::error);

	attempts_spin_->setEnabled(settings_.restart_stream_on_failure);
	delay_spin_->setEnabled(settings_.restart_stream_on_failure);
	refresh_status();
}

void PlayoutForgeDock::refresh_incidents()
{
	incidents_list_->clear();
	for (const StreamGuardian::Incident &incident : guardian_->incidents()) {
		const char *glyph = "ℹ";
		const char *colour = nullptr;
		switch (incident.severity) {
		case StreamGuardian::Severity::warning:
			glyph = "⚠";
			colour = ui::colour_warning;
			break;
		case StreamGuardian::Severity::error:
			glyph = "✖";
			colour = ui::colour_error;
			break;
		case StreamGuardian::Severity::info:
			break;
		}
		auto *entry = new QListWidgetItem(QString("%1  %2  %3")
							  .arg(incident.time.toString("HH:mm:ss"),
							       QString::fromUtf8(glyph), incident.message),
						  incidents_list_);
		entry->setToolTip(incident.time.toString(Qt::ISODate));
		if (colour)
			entry->setForeground(QColor(colour));
	}
	if (guardian_->incidents().empty()) {
		auto *entry = new QListWidgetItem(ui::text("PlayoutForge.Guardian.NoIncidents"), incidents_list_);
		entry->setForeground(QColor(ui::colour_muted));
		entry->setFlags(Qt::NoItemFlags);
	}
}

// ---------------------------------------------------------------------------

bool register_dock(const core::Logger &logger)
{
	std::filesystem::path config_dir;
	if (char *path = obs_module_config_path("")) {
		config_dir = ui::to_path(QString::fromUtf8(path));
		bfree(path);
	}

	auto widget = std::make_unique<PlayoutForgeDock>(logger, std::move(config_dir));
	if (!obs_frontend_add_dock_by_id(dock_id, obs_module_text("PlayoutForge.Dock.Title"), widget.get())) {
		logger.logf(core::LogLevel::warning, log_component, "failed to register dock '{}'", dock_id);
		return false;
	}

	// Registration succeeded: OBS now owns the widget.
	widget.release();
	return true;
}

} // namespace playoutforge
