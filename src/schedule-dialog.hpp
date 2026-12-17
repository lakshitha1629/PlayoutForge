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

#include <playoutforge/core/schedule.hpp>

#include <QDialog>

#include <array>
#include <string>
#include <vector>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QTimeEdit;
class QWidget;

namespace playoutforge {

// Creates or edits a single schedule event.
class ScheduleDialog final : public QDialog {
	Q_OBJECT

public:
	ScheduleDialog(const core::ScheduleEvent &event, const std::vector<std::string> &scene_names,
		       QWidget *parent = nullptr);

	[[nodiscard]] core::ScheduleEvent event() const;

	void accept() override;

private:
	void update_visibility();

	core::ScheduleEvent original_;
	QLineEdit *name_edit_ = nullptr;
	QComboBox *action_combo_ = nullptr;
	QLabel *scene_label_ = nullptr;
	QComboBox *scene_combo_ = nullptr;
	QComboBox *recurrence_combo_ = nullptr;
	QLabel *date_label_ = nullptr;
	QDateEdit *date_edit_ = nullptr;
	QTimeEdit *time_edit_ = nullptr;
	QLabel *weekdays_label_ = nullptr;
	QWidget *weekdays_row_ = nullptr;
	std::array<QCheckBox *, 7> weekday_checks_{};
	QCheckBox *enabled_check_ = nullptr;
	QLabel *error_label_ = nullptr;
};

// Localised display text for schedule values.
QString describe(core::ScheduleAction action);
QString describe_recurrence(const core::ScheduleEvent &event);

} // namespace playoutforge
