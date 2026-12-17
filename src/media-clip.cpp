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

#include "media-clip.hpp"

#include <playoutforge/core/media_library.hpp>

#include <obs-module.h>
#include <util/platform.h>

#include <QTimer>

#include <algorithm>
#include <cstdlib>
#include <string>

namespace playoutforge {

namespace {

constexpr const char *log_component = "player";
constexpr const char *clip_source_name = "PlayoutForge Clip";
constexpr std::int64_t open_timeout_ms = 10'000;
// How long to wait for the first frame of a video that is otherwise ready
// (some files with a video extension only contain audio).
constexpr std::int64_t picture_timeout_ms = 1'000;
// Streams may have no picture at all.
constexpr std::int64_t stream_picture_timeout_ms = 2'000;
constexpr std::int64_t max_audio_drift_ns = 100'000'000;

} // namespace

MediaClip::MediaClip(const core::MediaItem &item, std::optional<std::int64_t> resume_ms, const core::Logger &logger,
		     QObject *parent)
	: QObject(parent),
	  logger_(logger),
	  item_(item),
	  resume_ms_(resume_ms)
{
	if (item.path.find("://") != std::string::npos)
		type_ = Type::stream;
	else if (core::media_kind_from_path(item.path) == core::MediaKind::image)
		type_ = Type::image;

	timer_ = new QTimer(this);
	timer_->setTimerType(Qt::PreciseTimer);
	timer_->setInterval(core::ItemTransport::tick_interval_ms);
	connect(timer_, &QTimer::timeout, this, &MediaClip::tick);
}

MediaClip::~MediaClip()
{
	shutdown();
}

bool MediaClip::open()
{
	const bool stream = type_ == Type::stream;
	obs_data_t *settings = obs_data_create();
	obs_data_set_bool(settings, "is_local_file", !stream);
	obs_data_set_bool(settings, "looping", false);
	obs_data_set_bool(settings, "restart_on_activate", false);
	obs_data_set_bool(settings, "close_when_inactive", false);
	obs_data_set_bool(settings, "clear_on_media_end", false); // keep the last picture
	source_ = obs_source_create_private("ffmpeg_source", clip_source_name, settings);
	if (!source_) {
		obs_data_release(settings);
		return false;
	}

	// The file is set only now, so that an immediate failure is not missed.
	signal_handler_connect(obs_source_get_signal_handler(source_), "media_ended", handle_media_ended, this);
	obs_source_add_audio_capture_callback(source_, handle_audio, this);
	obs_source_inc_showing(source_);
	obs_add_tick_callback(handle_video_tick, this);
	obs_data_set_string(settings, stream ? "input" : "local_file", item_.path.c_str());
	obs_source_update(source_, settings);
	obs_data_release(settings);

	if (type_ == Type::timed)
		transport_.start({item_.mark_in_ms, item_.mark_out_ms, resume_ms_});
	else if (type_ == Type::image && resume_ms_ && *resume_ms_ < item_.image_duration_ms)
		image_offset_ms_ = *resume_ms_;
	open_clock_.start();
	timer_->start();
	return true;
}

void MediaClip::shutdown() noexcept
{
	over_ = true;
	on_air_ = false;
	timer_->stop();
	audio_output_ = nullptr;
	if (!source_)
		return;

	// Each of these waits for a callback already running on another thread, so
	// none can reach this object afterwards.
	obs_remove_tick_callback(handle_video_tick, this);
	obs_source_remove_audio_capture_callback(source_, handle_audio, this);
	signal_handler_disconnect(obs_source_get_signal_handler(source_), "media_ended", handle_media_ended, this);
	if (texrender_) {
		obs_enter_graphics();
		gs_texrender_destroy(texrender_);
		obs_leave_graphics();
		texrender_ = nullptr;
	}
	obs_source_dec_showing(source_);
	obs_source_release(source_);
	source_ = nullptr;
}

void MediaClip::take(obs_source_t *output)
{
	if (taken_ || over_ || !source_)
		return;
	taken_ = true;
	output_ = output;
	take_clock_.start();
	timer_->start();
	tick();
}

void MediaClip::pause()
{
	if (paused_ || over_ || !source_)
		return;
	if (type_ == Type::image) {
		if (on_air_)
			image_offset_ms_ += image_clock_.elapsed();
	} else {
		obs_source_media_play_pause(source_, true);
	}
	paused_ = true;
}

void MediaClip::resume()
{
	if (!paused_ || over_ || !source_)
		return;
	paused_ = false;
	if (type_ == Type::image) {
		image_clock_.start();
		return;
	}
	audio_resync_ = true;
	const std::lock_guard lock(hold_mutex_);
	if (!held_)
		obs_source_media_play_pause(source_, false);
}

void MediaClip::freeze()
{
	over_ = true;
	on_air_ = false;
	timer_->stop();
	audio_output_ = nullptr;
	set_hold(-1);
	if (source_ && type_ != Type::image && obs_source_media_get_state(source_) == OBS_MEDIA_STATE_PLAYING)
		obs_source_media_play_pause(source_, true);
}

void MediaClip::set_hold(std::int64_t position_ms)
{
	const std::lock_guard lock(hold_mutex_);
	if (!held_)
		hold_at_ms_ = position_ms;
}

// Runs on the OBS render thread.
void MediaClip::handle_video_tick(void *data, float)
{
	auto *self = static_cast<MediaClip *>(data);
	{
		// The UI thread can be busy for a while (for example while something is
		// being dragged), and nothing outside the marks may go on air.
		const std::lock_guard lock(self->hold_mutex_);
		if (self->hold_at_ms_ >= 0 && obs_source_media_get_time(self->source_) >= self->hold_at_ms_) {
			self->hold_at_ms_ = -1;
			self->held_ = true;
			obs_source_media_play_pause(self->source_, true);
		}
	}

	// OBS drops a decoded frame that is not drawn before the next tick. Drawing
	// it here keeps the first frame of a waiting clip, and the last frame of
	// one whose scene is not shown.
	obs_enter_graphics();
	if (!self->texrender_)
		self->texrender_ = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	gs_texrender_reset(self->texrender_);
	if (gs_texrender_begin(self->texrender_, 2, 2)) {
		gs_ortho(0.0f, 2.0f, 0.0f, 2.0f, -100.0f, 100.0f);
		obs_source_video_render(self->source_);
		gs_texrender_end(self->texrender_);
	}
	obs_leave_graphics();
}

// Runs on the OBS media thread.
void MediaClip::handle_audio(void *data, obs_source_t *, const audio_data *audio, bool)
{
	auto *self = static_cast<MediaClip *>(data);
	obs_source_t *output = self->audio_output_.load();
	obs_audio_info info = {};
	if (!output || !obs_get_audio_info(&info))
		return;

	// Media timestamps have their own origin, which moves with every seek and
	// pause. Packets arrive when they are due, so the arrival of the first one
	// after such a change places the clip on the system clock.
	const auto now = static_cast<std::int64_t>(os_gettime_ns());
	const auto timestamp = static_cast<std::int64_t>(audio->timestamp);
	if (self->audio_resync_.exchange(false) ||
	    std::abs(timestamp + self->audio_offset_ns_ - now) > max_audio_drift_ns)
		self->audio_offset_ns_ = now - timestamp;

	obs_source_audio out = {};
	for (std::size_t i = 0; i < MAX_AV_PLANES; ++i)
		out.data[i] = audio->data[i];
	out.frames = audio->frames;
	out.speakers = info.speakers;
	out.format = AUDIO_FORMAT_FLOAT_PLANAR;
	out.samples_per_sec = info.samples_per_sec;
	out.timestamp = static_cast<std::uint64_t>(timestamp + self->audio_offset_ns_);
	obs_source_output_audio(output, &out);
}

void MediaClip::handle_media_ended(void *data, calldata_t *)
{
	// Called on an OBS media thread. Qt drops the call if the clip has been
	// destroyed by the time the UI thread gets to it.
	auto *self = static_cast<MediaClip *>(data);
	QMetaObject::invokeMethod(self, [self] { self->on_media_ended(); }, Qt::QueuedConnection);
}

bool MediaClip::has_picture() const
{
	return obs_source_get_width(source_) > 0;
}

void MediaClip::tick()
{
	if (over_ || paused_ || !source_)
		return;

	switch (type_) {
	case Type::timed:
		tick_timed();
		break;
	case Type::image:
		if (on_air_) {
			if (image_position_ms() >= item_.image_duration_ms)
				end(true);
		} else if (has_picture()) {
			if (taken_)
				go_on_air();
			else
				timer_->stop();
		} else if (open_clock_.elapsed() > open_timeout_ms ||
			   (ended_clock_.isValid() && ended_clock_.elapsed() > picture_timeout_ms)) {
			end(false);
		}
		break;
	case Type::stream:
		if (!on_air_ && taken_ && (has_picture() || take_clock_.elapsed() > stream_picture_timeout_ms)) {
			timer_->stop();
			go_on_air();
		}
		break;
	}
}

void MediaClip::tick_timed()
{
	if (at_start_ && !on_air_) {
		const bool audio_only = core::media_kind_from_path(item_.path) == core::MediaKind::audio;
		if (!audio_only && !has_picture() && start_clock_.elapsed() < picture_timeout_ms)
			return;
		if (taken_)
			go_on_air();
		else
			timer_->stop();
		return;
	}

	const core::ItemTransport::Reading reading{obs_source_media_get_time(source_),
						   obs_source_media_get_duration(source_)};
	// A waiting clip stops exactly at its start point. Only a position before
	// it shows that the seek has been carried out.
	if (transport_.cueing() && seeked_) {
		const bool before_start = reading.position_ms > 0 && reading.position_ms < transport_.start_ms();
		if (taken_)
			set_hold(-1);
		else if (before_start)
			set_hold(transport_.start_ms());
	}

	switch (transport_.tick(reading)) {
	case core::ItemTransport::Action::none:
		break;
	case core::ItemTransport::Action::seek:
		seeked_ = true;
		obs_source_media_set_time(source_, transport_.start_ms());
		break;
	case core::ItemTransport::Action::reveal:
		at_start_ = true;
		start_clock_.start();
		if (!taken_)
			stand_by();
		tick_timed();
		break;
	case core::ItemTransport::Action::finish:
		logger_.logf(core::LogLevel::info, log_component, "'{}' reached Mark Out at {} ms", item_.title,
			     reading.position_ms);
		end(true);
		break;
	case core::ItemTransport::Action::fail:
		end(false);
		break;
	}
}

void MediaClip::stand_by()
{
	{
		const std::lock_guard lock(hold_mutex_);
		hold_at_ms_ = -1;
		if (!held_)
			obs_source_media_play_pause(source_, true);
		held_ = true;
	}
	// The clip has already played a little past its start point. Go back where
	// a seek is exact: to the beginning, and anywhere in audio files. In videos
	// it would land on the keyframe before the start point.
	if (transport_.start_ms() == 0 || core::media_kind_from_path(item_.path) == core::MediaKind::audio)
		obs_source_media_set_time(source_, transport_.start_ms());
	logger_.logf(core::LogLevel::info, log_component, "'{}' is ready, {} ms after opening", item_.title,
		     open_clock_.elapsed());
}

void MediaClip::go_on_air()
{
	on_air_ = true;
	audio_resync_ = true;
	audio_output_ = output_;
	std::int64_t position = 0;
	if (type_ == Type::image) {
		image_clock_.start();
		position = image_offset_ms_;
	} else if (type_ == Type::timed) {
		position = obs_source_media_get_time(source_);
		const std::lock_guard lock(hold_mutex_);
		hold_at_ms_ = item_.mark_out_ms.value_or(-1);
		if (held_)
			obs_source_media_play_pause(source_, false);
		held_ = false;
	}
	logger_.logf(core::LogLevel::info, log_component, "'{}' on air from {} ms after a wait of {} ms", item_.title,
		     position, take_clock_.elapsed());
	emit went_on_air();
}

void MediaClip::end(bool success)
{
	if (over_)
		return;
	over_ = true;
	timer_->stop();
	set_hold(-1);
	if (!success)
		logger_.logf(core::LogLevel::error, log_component, "could not open '{}'", item_.path);
	if (!taken_)
		return;
	if (success)
		emit finished();
	else
		emit failed();
}

void MediaClip::on_media_ended()
{
	if (over_ || !source_)
		return;
	// An image ends for OBS after its only frame, often before that frame can be
	// shown. Its own clock decides when it ends.
	if (type_ == Type::image) {
		ended_clock_.start();
		return;
	}
	// OBS also reports the end when it could not open the file at all.
	end(type_ == Type::stream || at_start_ || obs_source_media_get_duration(source_) > 0);
}

std::int64_t MediaClip::image_position_ms() const
{
	return image_offset_ms_ + (on_air_ && !paused_ ? image_clock_.elapsed() : 0);
}

std::optional<MediaClip::Progress> MediaClip::progress() const
{
	if (!source_)
		return std::nullopt;

	if (type_ == Type::image) {
		const std::int64_t position = std::min(image_position_ms(), item_.image_duration_ms);
		return Progress{position, item_.image_duration_ms, position};
	}

	const std::int64_t duration = obs_source_media_get_duration(source_);
	if (duration <= 0)
		return std::nullopt;
	const std::int64_t position = transport_.cueing() ? transport_.start_ms() : obs_source_media_get_time(source_);

	const std::int64_t begin = item_.mark_in_ms < duration ? item_.mark_in_ms : 0;
	const std::int64_t end = std::min(item_.mark_out_ms.value_or(duration), duration);
	const std::int64_t length = std::max<std::int64_t>(end - begin, 0);
	return Progress{std::clamp<std::int64_t>(position - begin, 0, length), length, position};
}

} // namespace playoutforge
