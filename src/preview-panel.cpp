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

#include "preview-panel.hpp"

#include "media-library-model.hpp"
#include "preview-engine.hpp"
#include "ui-helpers.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <climits>
#include <cmath>

namespace playoutforge {

namespace {

constexpr int refresh_interval_ms = 50;
constexpr float meter_floor_db = -60.0f;
constexpr float meter_decay_db = 1.5f; // per refresh

QToolButton *tool_button(QStyle::StandardPixmap icon, const char *tip_key, QWidget *parent)
{
	auto *button = new QToolButton(parent);
	button->setIcon(parent->style()->standardIcon(icon));
	button->setToolTip(ui::text(tip_key));
	button->setAccessibleName(ui::text(tip_key));
	button->setAutoRaise(true);
	return button;
}

QToolButton *text_button(const char *label_key, const char *tip_key, QWidget *parent)
{
	auto *button = new QToolButton(parent);
	button->setText(ui::text(label_key));
	button->setToolTip(ui::text(tip_key));
	button->setAccessibleName(ui::text(tip_key));
	return button;
}

// Like format_duration, but a position of zero reads "0:00.0" rather than "—".
QString format_position(std::int64_t ms)
{
	return ms <= 0 ? QString("0:00.0") : format_duration(ms);
}

QString format_db(float db)
{
	return std::isfinite(db) ? QString("%1 dB").arg(db, 0, 'f', 1) : QString::fromUtf8("−∞ dB");
}

} // namespace

// ---------------------------------------------------------------------------

LevelMeter::LevelMeter(QWidget *parent) : QWidget(parent)
{
	setMinimumSize(60, 8);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void LevelMeter::set_level(float db)
{
	const float clamped = std::isfinite(db) ? std::clamp(db, meter_floor_db, 0.0f) : meter_floor_db;
	// Instant attack, gradual release, like OBS's own meters.
	level_db_ = clamped >= level_db_ ? clamped : std::max(clamped, level_db_ - meter_decay_db);
	update();
}

void LevelMeter::paintEvent(QPaintEvent *)
{
	QPainter painter(this);
	const QRect area = rect();
	painter.fillRect(area, palette().color(QPalette::Base));

	auto x_for = [&area](float db) {
		return area.left() + static_cast<int>(area.width() * (db - meter_floor_db) / -meter_floor_db);
	};
	const int level_x = x_for(level_db_);
	const int warn_x = x_for(-20.0f);
	const int error_x = x_for(-9.0f);

	auto segment = [&](int from, int to, const char *colour) {
		const int right = std::min(to, level_x);
		if (right > from)
			painter.fillRect(QRect(from, area.top(), right - from, area.height()), QColor(colour));
	};
	segment(area.left(), warn_x, ui::colour_success);
	segment(warn_x, error_x, ui::colour_warning);
	segment(error_x, area.right() + 1, ui::colour_error);
}

// ---------------------------------------------------------------------------

TimelineSlider::TimelineSlider(QWidget *parent) : QSlider(Qt::Horizontal, parent)
{
	setRange(0, 0);
	setPageStep(5000);
	setSingleStep(1000);
	setTracking(true);
}

void TimelineSlider::set_marks(std::int64_t in_ms, std::optional<std::int64_t> out_ms)
{
	in_ms_ = in_ms;
	out_ms_ = out_ms;
	update();
}

void TimelineSlider::paintEvent(QPaintEvent *event)
{
	QSlider::paintEvent(event);
	if (maximum() <= 0 || (in_ms_ <= 0 && !out_ms_))
		return;

	QStyleOptionSlider option;
	initStyleOption(&option);
	const QRect groove = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, this);
	const QRect handle = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
	const int span = groove.width() - handle.width();
	auto x_for = [&](std::int64_t ms) {
		const int value = static_cast<int>(std::clamp<std::int64_t>(ms, 0, maximum()));
		return groove.left() + handle.width() / 2 +
		       QStyle::sliderPositionFromValue(minimum(), maximum(), value, span);
	};

	const int left = x_for(in_ms_);
	const int right = x_for(out_ms_.value_or(maximum()));
	QPainter painter(this);
	QColor range(ui::colour_primary);
	range.setAlpha(90);
	painter.fillRect(QRect(left, groove.center().y() - 3, std::max(right - left, 1), 6), range);
	painter.setPen(QColor(ui::colour_primary));
	painter.drawLine(left, groove.top(), left, groove.bottom());
	painter.drawLine(right, groove.top(), right, groove.bottom());
}

void TimelineSlider::mousePressEvent(QMouseEvent *event)
{
	// Clicking the groove jumps straight to that position.
	if (event->button() == Qt::LeftButton && maximum() > 0) {
		QStyleOptionSlider option;
		initStyleOption(&option);
		const QRect handle = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
		if (!handle.contains(event->position().toPoint())) {
			const int x = static_cast<int>(event->position().x()) - handle.width() / 2;
			const int value =
				QStyle::sliderValueFromPosition(minimum(), maximum(), x, width() - handle.width());
			setValue(value);
			emit sliderMoved(value);
			emit sliderReleased();
		}
	}
	QSlider::mousePressEvent(event);
}

// ---------------------------------------------------------------------------

FloatingPreview::FloatingPreview(QWidget *parent) : QWidget(parent, Qt::Window)
{
	setWindowTitle(ui::text("PlayoutForge.Preview.FloatingTitle"));
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	display_ = new PreviewDisplay(this);
	layout->addWidget(display_);
	resize(640, 360);
	connect(display_, &PreviewDisplay::double_clicked, this, &FloatingPreview::toggle_fullscreen);
}

void FloatingPreview::toggle_fullscreen()
{
	if (isFullScreen())
		showNormal();
	else
		showFullScreen();
}

void FloatingPreview::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape) {
		if (isFullScreen())
			showNormal();
		else
			hide();
		return;
	}
	if (event->key() == Qt::Key_F11) {
		toggle_fullscreen();
		return;
	}
	QWidget::keyPressEvent(event);
}

// ---------------------------------------------------------------------------

PreviewPanel::PreviewPanel(PreviewEngine &engine, QWidget *parent) : QWidget(parent), engine_(engine)
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(4);

	auto *header = new QHBoxLayout();
	title_label_ = new QLabel(this);
	title_label_->setTextFormat(Qt::PlainText);
	title_label_->setMinimumWidth(1);
	isolation_label_ = new QLabel(this);
	isolation_label_->setToolTip(ui::text("PlayoutForge.Preview.Isolated.Tip"));
	header->addWidget(title_label_, 1);
	header->addWidget(isolation_label_);
	layout->addLayout(header);

	display_ = new PreviewDisplay(this);
	display_->setMinimumSize(240, 135);
	layout->addWidget(display_, 1);

	controls_ = new QWidget(this);
	auto *controls_layout = new QVBoxLayout(controls_);
	controls_layout->setContentsMargins(0, 0, 0, 0);
	controls_layout->setSpacing(2);

	auto *timeline_row = new QHBoxLayout();
	timeline_ = new TimelineSlider(controls_);
	timeline_->setAccessibleName(ui::text("PlayoutForge.Preview.Timeline"));
	time_label_ = new QLabel(controls_);
	QFont mono = time_label_->font();
	mono.setStyleHint(QFont::Monospace);
	mono.setFamilies({"Cascadia Mono", "Consolas", "Courier New"});
	time_label_->setFont(mono);
	timeline_row->addWidget(timeline_, 1);
	timeline_row->addWidget(time_label_);
	controls_layout->addLayout(timeline_row);

	auto *transport = new QHBoxLayout();
	transport->setSpacing(1);
	auto *previous = tool_button(QStyle::SP_MediaSkipBackward, "PlayoutForge.Preview.Previous.Tip", controls_);
	auto *step_back = tool_button(QStyle::SP_MediaSeekBackward, "PlayoutForge.Preview.StepBack.Tip", controls_);
	play_button_ = tool_button(QStyle::SP_MediaPlay, "PlayoutForge.Preview.Play.Tip", controls_);
	auto *stop = tool_button(QStyle::SP_MediaStop, "PlayoutForge.Preview.Stop.Tip", controls_);
	auto *step_forward =
		tool_button(QStyle::SP_MediaSeekForward, "PlayoutForge.Preview.StepForward.Tip", controls_);
	auto *next = tool_button(QStyle::SP_MediaSkipForward, "PlayoutForge.Preview.Next.Tip", controls_);
	auto *restart = tool_button(QStyle::SP_BrowserReload, "PlayoutForge.Preview.Restart.Tip", controls_);
	loop_button_ = text_button("PlayoutForge.Preview.Loop", "PlayoutForge.Preview.Loop.Tip", controls_);
	loop_button_->setCheckable(true);
	for (QToolButton *button : {previous, step_back, play_button_, stop, step_forward, next, restart})
		transport->addWidget(button);
	transport->addSpacing(8);
	transport->addWidget(loop_button_);
	transport->addStretch();

	auto *mark_in_button = text_button("PlayoutForge.Preview.MarkIn", "PlayoutForge.Preview.MarkIn.Tip", controls_);
	auto *mark_out_button =
		text_button("PlayoutForge.Preview.MarkOut", "PlayoutForge.Preview.MarkOut.Tip", controls_);
	auto *clear_marks_button =
		text_button("PlayoutForge.Preview.ClearMarks", "PlayoutForge.Preview.ClearMarks.Tip", controls_);
	auto *poster_button = text_button("PlayoutForge.Preview.Poster", "PlayoutForge.Preview.Poster.Tip", controls_);
	video_buttons_ = {step_back, step_forward, poster_button};
	timed_buttons_ = {mark_in_button, mark_out_button, clear_marks_button};
	for (QToolButton *button : {mark_in_button, mark_out_button, clear_marks_button, poster_button})
		transport->addWidget(button);
	controls_layout->addLayout(transport);

	auto *marks_row = new QHBoxLayout();
	marks_label_ = new QLabel(controls_);
	marks_label_->setStyleSheet(QString("color: %1;").arg(ui::colour_muted));
	marks_row->addWidget(marks_label_, 1);
	scaling_combo_ = new QComboBox(controls_);
	scaling_combo_->addItem(ui::text("PlayoutForge.Preview.Scaling.Fit"), static_cast<int>(PreviewScaling::fit));
	scaling_combo_->addItem(ui::text("PlayoutForge.Preview.Scaling.Fill"), static_cast<int>(PreviewScaling::fill));
	scaling_combo_->addItem(ui::text("PlayoutForge.Preview.Scaling.Original"),
				static_cast<int>(PreviewScaling::original));
	scaling_combo_->setToolTip(ui::text("PlayoutForge.Preview.Scaling.Tip"));
	marks_row->addWidget(scaling_combo_);
	auto *pop_out = tool_button(QStyle::SP_TitleBarNormalButton, "PlayoutForge.Preview.PopOut.Tip", controls_);
	auto *fullscreen = tool_button(QStyle::SP_TitleBarMaxButton, "PlayoutForge.Preview.Fullscreen.Tip", controls_);
	marks_row->addWidget(pop_out);
	marks_row->addWidget(fullscreen);
	controls_layout->addLayout(marks_row);

	auto *audio_row = new QHBoxLayout();
	monitor_button_ = text_button("PlayoutForge.Preview.Listen", "PlayoutForge.Preview.Listen.Tip", controls_);
	monitor_button_->setCheckable(true);
	volume_slider_ = new QSlider(Qt::Horizontal, controls_);
	volume_slider_->setRange(0, 100);
	volume_slider_->setValue(100);
	volume_slider_->setMaximumWidth(90);
	volume_slider_->setToolTip(ui::text("PlayoutForge.Preview.Volume.Tip"));
	volume_slider_->setAccessibleName(ui::text("PlayoutForge.Preview.Volume.Tip"));
	auto *meters = new QVBoxLayout();
	meters->setSpacing(2);
	auto *preview_row = new QHBoxLayout();
	auto *programme_row = new QHBoxLayout();
	auto *preview_label = new QLabel(ui::text("PlayoutForge.Preview.MeterPreview"), controls_);
	auto *programme_label = new QLabel(ui::text("PlayoutForge.Preview.MeterProgramme"), controls_);
	preview_label->setMinimumWidth(70);
	programme_label->setMinimumWidth(70);
	preview_meter_ = new LevelMeter(controls_);
	programme_meter_ = new LevelMeter(controls_);
	preview_meter_->setToolTip(ui::text("PlayoutForge.Preview.MeterPreview.Tip"));
	programme_meter_->setToolTip(ui::text("PlayoutForge.Preview.MeterProgramme.Tip"));
	preview_row->addWidget(preview_label);
	preview_row->addWidget(preview_meter_, 1);
	programme_row->addWidget(programme_label);
	programme_row->addWidget(programme_meter_, 1);
	meters->addLayout(preview_row);
	meters->addLayout(programme_row);
	audio_row->addWidget(monitor_button_);
	audio_row->addWidget(volume_slider_);
	audio_row->addLayout(meters, 1);
	controls_layout->addLayout(audio_row);

	layout->addWidget(controls_);

	floating_ = new FloatingPreview(this);

	connect(&engine_, &PreviewEngine::source_changed, this, [this](obs_source_t *source) {
		display_->set_source(source);
		floating_->display()->set_source(source);
		refresh_controls();
	});
	connect(&engine_, &PreviewEngine::state_changed, this, &PreviewPanel::refresh_controls);
	connect(&engine_, &PreviewEngine::monitoring_blocked, this, [this](const QString &reason) {
		refresh_controls();
		emit message(ui::text("PlayoutForge.Preview.MonitoringStopped").arg(reason), true);
	});

	connect(previous, &QToolButton::clicked, this, &PreviewPanel::previous_requested);
	connect(next, &QToolButton::clicked, this, &PreviewPanel::next_requested);
	connect(step_back, &QToolButton::clicked, this, [this] { engine_.step(-1); });
	connect(step_forward, &QToolButton::clicked, this, [this] { engine_.step(1); });
	connect(play_button_, &QToolButton::clicked, this, [this] { engine_.toggle_play(); });
	connect(stop, &QToolButton::clicked, this, [this] { engine_.stop(); });
	connect(restart, &QToolButton::clicked, this, [this] { engine_.restart(); });
	connect(loop_button_, &QToolButton::toggled, this, [this](bool on) {
		engine_.set_loop(on);
		emit loop_changed(on);
	});
	connect(mark_in_button, &QToolButton::clicked, this, &PreviewPanel::mark_in);
	connect(mark_out_button, &QToolButton::clicked, this, &PreviewPanel::mark_out);
	connect(clear_marks_button, &QToolButton::clicked, this, &PreviewPanel::clear_marks);
	connect(poster_button, &QToolButton::clicked, this, &PreviewPanel::set_poster_frame);
	connect(pop_out, &QToolButton::clicked, this, [this] { show_floating(false); });
	connect(fullscreen, &QToolButton::clicked, this, [this] { show_floating(true); });
	connect(display_, &PreviewDisplay::double_clicked, this, [this] { show_floating(true); });
	connect(scaling_combo_, &QComboBox::currentIndexChanged, this, [this](int) {
		const auto scaling = static_cast<PreviewScaling>(scaling_combo_->currentData().toInt());
		display_->set_scaling(scaling);
		floating_->display()->set_scaling(scaling);
	});
	connect(monitor_button_, &QToolButton::clicked, this, &PreviewPanel::toggle_monitoring);
	connect(volume_slider_, &QSlider::valueChanged, this,
		[this](int value) { engine_.set_volume(static_cast<float>(value) / 100.0f); });

	connect(timeline_, &QSlider::sliderPressed, this, [this] { scrubbing_ = true; });
	connect(timeline_, &QSlider::sliderMoved, this, [this](int value) { engine_.seek(value); });
	connect(timeline_, &QSlider::sliderReleased, this, [this] {
		scrubbing_ = false;
		engine_.seek(timeline_->value());
	});

	timer_ = new QTimer(this);
	connect(timer_, &QTimer::timeout, this, &PreviewPanel::refresh);
	timer_->start(refresh_interval_ms);

	refresh_controls();
}

PreviewPanel::~PreviewPanel()
{
	display_->set_source(nullptr);
	floating_->display()->set_source(nullptr);
}

void PreviewPanel::mark_in()
{
	const auto &asset = engine_.asset();
	if (!asset || !marks_setter_ || asset->kind == core::MediaKind::image)
		return;
	std::optional<std::int64_t> out = asset->mark_out_ms;
	const std::int64_t position = engine_.position_ms();
	if (out && *out <= position)
		out.reset(); // a new In after the old Out starts a fresh range
	if (auto result = marks_setter_(position, out); !result)
		emit message(ui::from_utf8(result.error().message), true);
	refresh_controls();
}

void PreviewPanel::mark_out()
{
	const auto &asset = engine_.asset();
	if (!asset || !marks_setter_ || asset->kind == core::MediaKind::image)
		return;
	if (auto result = marks_setter_(asset->mark_in_ms, engine_.position_ms()); !result)
		emit message(ui::from_utf8(result.error().message), true);
	refresh_controls();
}

void PreviewPanel::clear_marks()
{
	if (!engine_.asset() || !marks_setter_)
		return;
	if (auto result = marks_setter_(0, std::nullopt); !result)
		emit message(ui::from_utf8(result.error().message), true);
	refresh_controls();
}

void PreviewPanel::set_poster_frame()
{
	if (!engine_.asset() || engine_.asset()->kind != core::MediaKind::video)
		return;
	const std::int64_t position = engine_.position_ms();
	display_->capture_frame([this, position](const QImage &frame) { emit poster_captured(frame, position); });
}

void PreviewPanel::show_floating(bool fullscreen)
{
	if (fullscreen)
		floating_->showFullScreen();
	else
		floating_->showNormal();
	floating_->raise();
	floating_->activateWindow();
}

void PreviewPanel::toggle_monitoring()
{
	const bool enable = !engine_.monitoring();
	if (auto result = engine_.set_monitoring(enable); !result)
		emit message(
			ui::text("PlayoutForge.Preview.MonitoringBlocked").arg(ui::from_utf8(result.error().message)),
			true);
	refresh_controls();
}

void PreviewPanel::set_scaling(PreviewScaling scaling)
{
	scaling_combo_->setCurrentIndex(std::max(0, scaling_combo_->findData(static_cast<int>(scaling))));
}

void PreviewPanel::set_volume_percent(int percent)
{
	volume_slider_->setValue(std::clamp(percent, 0, 100));
}

int PreviewPanel::volume_percent() const
{
	return volume_slider_->value();
}

void PreviewPanel::set_loop(bool loop)
{
	loop_button_->setChecked(loop);
}

void PreviewPanel::refresh()
{
	preview_meter_->set_level(engine_.take_preview_peak());
	const float programme = engine_.take_programme_peak();
	programme_meter_->set_level(programme);
	programme_meter_->setToolTip(ui::text("PlayoutForge.Preview.MeterProgramme.Tip") + "\n" + format_db(programme));

	const bool loaded = engine_.asset().has_value();
	const std::int64_t duration = engine_.duration_ms();
	const std::int64_t position = engine_.position_ms();
	if (!scrubbing_) {
		const QSignalBlocker block(timeline_);
		timeline_->setRange(0, static_cast<int>(std::min<std::int64_t>(duration, INT_MAX)));
		timeline_->setValue(static_cast<int>(std::min<std::int64_t>(position, INT_MAX)));
	}
	time_label_->setText(loaded ? format_position(position) + " / " + format_duration(duration)
				    : QString("--:-- / --:--"));

	const bool isolated = engine_.isolated();
	isolation_label_->setText(
		ui::text(isolated ? "PlayoutForge.Preview.Isolated" : "PlayoutForge.Preview.NotIsolated"));
	isolation_label_->setStyleSheet(QString("color: %1;").arg(isolated ? ui::colour_muted : ui::colour_error));
}

void PreviewPanel::refresh_controls()
{
	const auto &asset = engine_.asset();
	controls_->setEnabled(asset.has_value());
	// Frame steps and poster frames need video; images have no marks.
	for (QToolButton *button : video_buttons_)
		button->setEnabled(asset && asset->kind == core::MediaKind::video);
	for (QToolButton *button : timed_buttons_)
		button->setEnabled(asset && asset->kind != core::MediaKind::image);

	QString state;
	switch (engine_.state()) {
	case PreviewEngine::State::empty:
		state = ui::text("PlayoutForge.Preview.State.Empty");
		break;
	case PreviewEngine::State::loading:
		state = ui::text("PlayoutForge.Preview.State.Loading");
		break;
	case PreviewEngine::State::playing:
		state = ui::text("PlayoutForge.Preview.State.Playing");
		break;
	case PreviewEngine::State::paused:
		state = ui::text("PlayoutForge.Preview.State.Paused");
		break;
	case PreviewEngine::State::stopped:
		state = ui::text("PlayoutForge.Preview.State.Stopped");
		break;
	case PreviewEngine::State::ended:
		state = ui::text("PlayoutForge.Preview.State.Ended");
		break;
	case PreviewEngine::State::error:
		state = ui::text("PlayoutForge.Preview.State.Error");
		break;
	}
	title_label_->setText(asset ? QString("%1 — %2").arg(ui::from_utf8(asset->title), state) : state);

	const bool playing = engine_.state() == PreviewEngine::State::playing;
	play_button_->setIcon(style()->standardIcon(playing ? QStyle::SP_MediaPause : QStyle::SP_MediaPlay));
	play_button_->setToolTip(
		ui::text(playing ? "PlayoutForge.Preview.Pause.Tip" : "PlayoutForge.Preview.Play.Tip"));

	{
		const QSignalBlocker block(monitor_button_);
		monitor_button_->setChecked(engine_.monitoring());
	}
	{
		const QSignalBlocker block(loop_button_);
		loop_button_->setChecked(engine_.loop());
	}

	if (asset && asset->kind != core::MediaKind::image) {
		timeline_->set_marks(asset->mark_in_ms, asset->mark_out_ms);
		const bool trimmed = asset->mark_in_ms > 0 || asset->mark_out_ms;
		marks_label_->setText(trimmed ? ui::text("PlayoutForge.Preview.Marks")
							.arg(format_position(asset->mark_in_ms),
							     asset->mark_out_ms ? format_duration(*asset->mark_out_ms)
										: ui::text("PlayoutForge.Preview.End"),
							     format_duration(core::effective_duration_ms(*asset)))
					      : ui::text("PlayoutForge.Preview.NoMarks"));
	} else {
		timeline_->set_marks(0, std::nullopt);
		marks_label_->setText(asset ? ui::text("PlayoutForge.Preview.ImageDuration")
						      .arg(format_duration(asset->image_duration_ms))
					    : QString());
	}
}

} // namespace playoutforge
