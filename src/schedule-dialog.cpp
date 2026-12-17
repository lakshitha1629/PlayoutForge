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

#include "schedule-dialog.hpp"

#include "ui-helpers.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QTimeEdit>
#include <QVBoxLayout>

namespace playoutforge {

namespace {

using namespace std::chrono;

// Display order Monday..Sunday; values are std::chrono weekday encodings.
constexpr std::array<unsigned, 7> weekday_order = {1, 2, 3, 4, 5, 6, 0};

QDate to_qdate(const year_month_day &date)
{
	return QDate(static_cast<int>(date.year()), static_cast<int>(static_cast<unsigned>(date.month())),
		     static_cast<int>(static_cast<unsigned>(date.day())));
}

year_month_day from_qdate(const QDate &date)
{
	return year_month_day{year{date.year()}, month{static_cast<unsigned>(date.month())},
			      day{static_cast<unsigned>(date.day())}};
}

QString weekday_name(unsigned encoding, QLocale::FormatType format)
{
	// Qt numbers days Monday = 1 ... Sunday = 7.
	return QLocale().dayName(encoding == 0 ? 7 : static_cast<int>(encoding), format);
}

} // namespace

QString describe(core::ScheduleAction action)
{
	switch (action) {
	case core::ScheduleAction::start_playlist:
		return ui::text("PlayoutForge.Schedule.Action.StartPlaylist");
	case core::ScheduleAction::stop_playback:
		return ui::text("PlayoutForge.Schedule.Action.StopPlayback");
	case core::ScheduleAction::start_streaming:
		return ui::text("PlayoutForge.Schedule.Action.StartStreaming");
	case core::ScheduleAction::stop_streaming:
		return ui::text("PlayoutForge.Schedule.Action.StopStreaming");
	case core::ScheduleAction::switch_scene:
		return ui::text("PlayoutForge.Schedule.Action.SwitchScene");
	}
	return {};
}

QString describe_recurrence(const core::ScheduleEvent &event)
{
	switch (event.recurrence) {
	case core::Recurrence::once:
		return QLocale().toString(to_qdate(event.date), QLocale::ShortFormat);
	case core::Recurrence::daily:
		return ui::text("PlayoutForge.Schedule.Repeat.Daily");
	case core::Recurrence::weekly: {
		QStringList days;
		for (unsigned encoding : weekday_order) {
			if (event.weekdays & core::weekday_bit(weekday{encoding}))
				days.push_back(weekday_name(encoding, QLocale::ShortFormat));
		}
		return days.join(", ");
	}
	}
	return {};
}

ScheduleDialog::ScheduleDialog(const core::ScheduleEvent &event, const std::vector<std::string> &scene_names,
			       QWidget *parent)
	: QDialog(parent),
	  original_(event)
{
	setWindowTitle(ui::text(event.name.empty() ? "PlayoutForge.Schedule.Dialog.NewTitle"
						   : "PlayoutForge.Schedule.Dialog.EditTitle"));
	setMinimumWidth(380);

	auto *layout = new QVBoxLayout(this);
	auto *form = new QFormLayout();
	layout->addLayout(form);

	name_edit_ = new QLineEdit(ui::from_utf8(event.name), this);
	name_edit_->setPlaceholderText(ui::text("PlayoutForge.Schedule.Dialog.NamePlaceholder"));
	form->addRow(ui::text("PlayoutForge.Schedule.Dialog.Name"), name_edit_);

	action_combo_ = new QComboBox(this);
	for (auto action : {core::ScheduleAction::start_playlist, core::ScheduleAction::stop_playback,
			    core::ScheduleAction::start_streaming, core::ScheduleAction::stop_streaming,
			    core::ScheduleAction::switch_scene})
		action_combo_->addItem(describe(action), static_cast<int>(action));
	action_combo_->setCurrentIndex(action_combo_->findData(static_cast<int>(event.action)));
	form->addRow(ui::text("PlayoutForge.Schedule.Dialog.Action"), action_combo_);

	scene_combo_ = new QComboBox(this);
	scene_combo_->setEditable(true);
	for (const std::string &scene : scene_names)
		scene_combo_->addItem(ui::from_utf8(scene));
	scene_combo_->setCurrentText(ui::from_utf8(event.scene_name));
	scene_label_ = new QLabel(ui::text("PlayoutForge.Schedule.Dialog.Scene"), this);
	form->addRow(scene_label_, scene_combo_);

	recurrence_combo_ = new QComboBox(this);
	recurrence_combo_->addItem(ui::text("PlayoutForge.Schedule.Repeat.Once"),
				   static_cast<int>(core::Recurrence::once));
	recurrence_combo_->addItem(ui::text("PlayoutForge.Schedule.Repeat.Daily"),
				   static_cast<int>(core::Recurrence::daily));
	recurrence_combo_->addItem(ui::text("PlayoutForge.Schedule.Repeat.Weekly"),
				   static_cast<int>(core::Recurrence::weekly));
	recurrence_combo_->setCurrentIndex(recurrence_combo_->findData(static_cast<int>(event.recurrence)));
	form->addRow(ui::text("PlayoutForge.Schedule.Dialog.Repeat"), recurrence_combo_);

	date_edit_ = new QDateEdit(to_qdate(event.date), this);
	date_edit_->setCalendarPopup(true);
	date_edit_->setDisplayFormat(QLocale().dateFormat(QLocale::ShortFormat));
	date_label_ = new QLabel(this);
	form->addRow(date_label_, date_edit_);

	const auto tod = hh_mm_ss<seconds>(event.time_of_day);
	time_edit_ = new QTimeEdit(QTime(static_cast<int>(tod.hours().count()), static_cast<int>(tod.minutes().count()),
					 static_cast<int>(tod.seconds().count())),
				   this);
	time_edit_->setDisplayFormat("HH:mm:ss");
	form->addRow(ui::text("PlayoutForge.Schedule.Dialog.Time"), time_edit_);

	weekdays_row_ = new QWidget(this);
	auto *weekdays_layout = new QHBoxLayout(weekdays_row_);
	weekdays_layout->setContentsMargins(0, 0, 0, 0);
	for (std::size_t i = 0; i < weekday_order.size(); ++i) {
		const unsigned encoding = weekday_order[i];
		auto *check = new QCheckBox(weekday_name(encoding, QLocale::ShortFormat), weekdays_row_);
		check->setChecked(event.weekdays & core::weekday_bit(weekday{encoding}));
		weekdays_layout->addWidget(check);
		weekday_checks_[i] = check;
	}
	weekdays_label_ = new QLabel(ui::text("PlayoutForge.Schedule.Dialog.Days"), this);
	form->addRow(weekdays_label_, weekdays_row_);

	enabled_check_ = new QCheckBox(ui::text("PlayoutForge.Schedule.Dialog.Enabled"), this);
	enabled_check_->setChecked(event.enabled);
	form->addRow(QString(), enabled_check_);

	auto *zone_hint = new QLabel(ui::text("PlayoutForge.Schedule.Dialog.TimeZoneHint"), this);
	zone_hint->setWordWrap(true);
	zone_hint->setStyleSheet(QString("color: %1;").arg(ui::colour_muted));
	layout->addWidget(zone_hint);

	error_label_ = new QLabel(this);
	error_label_->setWordWrap(true);
	error_label_->setStyleSheet(QString("color: %1;").arg(ui::colour_error));
	error_label_->hide();
	layout->addWidget(error_label_);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &ScheduleDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &ScheduleDialog::reject);
	layout->addWidget(buttons);

	connect(action_combo_, &QComboBox::currentIndexChanged, this, [this](int) { update_visibility(); });
	connect(recurrence_combo_, &QComboBox::currentIndexChanged, this, [this](int) { update_visibility(); });
	update_visibility();
	name_edit_->setFocus();
}

void ScheduleDialog::update_visibility()
{
	const auto action = static_cast<core::ScheduleAction>(action_combo_->currentData().toInt());
	const bool scene = action == core::ScheduleAction::switch_scene;
	scene_label_->setVisible(scene);
	scene_combo_->setVisible(scene);

	const auto recurrence = static_cast<core::Recurrence>(recurrence_combo_->currentData().toInt());
	const bool weekly = recurrence == core::Recurrence::weekly;
	weekdays_label_->setVisible(weekly);
	weekdays_row_->setVisible(weekly);
	date_label_->setText(ui::text(recurrence == core::Recurrence::once ? "PlayoutForge.Schedule.Dialog.Date"
									   : "PlayoutForge.Schedule.Dialog.StartDate"));
	adjustSize();
}

core::ScheduleEvent ScheduleDialog::event() const
{
	core::ScheduleEvent result = original_;
	result.name = ui::to_utf8(name_edit_->text().trimmed());
	if (result.name.empty())
		result.name = ui::to_utf8(action_combo_->currentText());
	result.action = static_cast<core::ScheduleAction>(action_combo_->currentData().toInt());
	result.scene_name = result.action == core::ScheduleAction::switch_scene
				    ? ui::to_utf8(scene_combo_->currentText().trimmed())
				    : std::string();
	result.recurrence = static_cast<core::Recurrence>(recurrence_combo_->currentData().toInt());
	result.date = from_qdate(date_edit_->date());
	const QTime time = time_edit_->time();
	result.time_of_day = hours(time.hour()) + minutes(time.minute()) + seconds(time.second());
	result.weekdays = 0;
	if (result.recurrence == core::Recurrence::weekly) {
		for (std::size_t i = 0; i < weekday_order.size(); ++i) {
			if (weekday_checks_[i]->isChecked())
				result.weekdays |= core::weekday_bit(weekday{weekday_order[i]});
		}
	}
	result.enabled = enabled_check_->isChecked();
	return result;
}

void ScheduleDialog::accept()
{
	const core::ScheduleEvent candidate = event();
	QString problem;
	if (candidate.action == core::ScheduleAction::switch_scene && candidate.scene_name.empty())
		problem = ui::text("PlayoutForge.Schedule.Dialog.NeedScene");
	else if (candidate.recurrence == core::Recurrence::weekly && candidate.weekdays == 0)
		problem = ui::text("PlayoutForge.Schedule.Dialog.NeedDays");
	else if (auto valid = core::validate(candidate); !valid)
		problem = ui::from_utf8(valid.error().message);

	if (!problem.isEmpty()) {
		error_label_->setText(problem);
		error_label_->show();
		return;
	}
	QDialog::accept();
}

} // namespace playoutforge
