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

#include "preview-display.hpp"

#include <playoutforge/core/result.hpp>

#include <QSlider>
#include <QWidget>

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QToolButton;
class QTimer;

namespace playoutforge {

class PreviewEngine;

// Horizontal peak meter, -60 to 0 dBFS.
class LevelMeter final : public QWidget {
	Q_OBJECT

public:
	explicit LevelMeter(QWidget *parent = nullptr);
	void set_level(float db);
	QSize sizeHint() const override { return {120, 8}; }

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	float level_db_ = -60.0f;
};

// Seek bar that also shows the Mark In / Mark Out range.
class TimelineSlider final : public QSlider {
	Q_OBJECT

public:
	explicit TimelineSlider(QWidget *parent = nullptr);
	void set_marks(std::int64_t in_ms, std::optional<std::int64_t> out_ms);

protected:
	void paintEvent(QPaintEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;

private:
	std::int64_t in_ms_ = 0;
	std::optional<std::int64_t> out_ms_;
};

// Separate top-level preview window, optionally fullscreen. It shows the same
// private preview source as the Manager.
class FloatingPreview final : public QWidget {
	Q_OBJECT

public:
	explicit FloatingPreview(QWidget *parent = nullptr);
	PreviewDisplay *display() const noexcept { return display_; }
	void toggle_fullscreen();

protected:
	void keyPressEvent(QKeyEvent *event) override;

private:
	PreviewDisplay *display_ = nullptr;
};

class PreviewPanel final : public QWidget {
	Q_OBJECT

public:
	using MarksSetter = std::function<core::Result<void>(std::int64_t in_ms, std::optional<std::int64_t> out_ms)>;

	PreviewPanel(PreviewEngine &engine, QWidget *parent = nullptr);
	~PreviewPanel() override;

	void set_marks_setter(MarksSetter setter) { marks_setter_ = std::move(setter); }
	PreviewDisplay *display() const noexcept { return display_; }

	// Actions shared with the Manager menus.
	void mark_in();
	void mark_out();
	void clear_marks();
	void set_poster_frame();
	void show_floating(bool fullscreen);
	void toggle_monitoring();
	void set_scaling(PreviewScaling scaling);
	[[nodiscard]] PreviewScaling scaling() const noexcept { return display_->scaling(); }
	void set_volume_percent(int percent);
	[[nodiscard]] int volume_percent() const;
	void set_loop(bool loop);

signals:
	void previous_requested();
	void next_requested();
	// A poster frame was captured at `position_ms` (null image if capture failed).
	void poster_captured(const QImage &frame, std::int64_t position_ms);
	void message(const QString &text, bool error);
	void loop_changed(bool loop);

private:
	void refresh();
	void refresh_controls();

	PreviewEngine &engine_;
	MarksSetter marks_setter_;
	PreviewDisplay *display_ = nullptr;
	FloatingPreview *floating_ = nullptr;
	QLabel *title_label_ = nullptr;
	QLabel *isolation_label_ = nullptr;
	TimelineSlider *timeline_ = nullptr;
	QLabel *time_label_ = nullptr;
	QToolButton *play_button_ = nullptr;
	QToolButton *loop_button_ = nullptr;
	std::vector<QToolButton *> video_buttons_;
	std::vector<QToolButton *> timed_buttons_;
	QToolButton *monitor_button_ = nullptr;
	QSlider *volume_slider_ = nullptr;
	QComboBox *scaling_combo_ = nullptr;
	LevelMeter *preview_meter_ = nullptr;
	LevelMeter *programme_meter_ = nullptr;
	QLabel *marks_label_ = nullptr;
	QWidget *controls_ = nullptr;
	QTimer *timer_ = nullptr;
	bool scrubbing_ = false;
};

} // namespace playoutforge
