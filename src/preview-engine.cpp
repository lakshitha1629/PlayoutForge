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

#include "preview-engine.hpp"

#include "ui-helpers.hpp"

#include <obs.h>
#include <obs-audio-controls.h>
#include <media-io/audio-io.h>

#include <QMetaObject>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#endif

namespace playoutforge {

namespace {

constexpr const char *preview_source_name = "PlayoutForge Preview";
constexpr int tick_interval_ms = 30;
constexpr int safety_check_every_ticks = 66; // about 2 s
constexpr int max_open_polls = 333;          // about 10 s
constexpr int seek_retry_ticks = 5;          // re-issue a lost seek every 150 ms
constexpr int max_seek_attempts = 3;
constexpr std::int64_t seek_tolerance_ms = 120;
constexpr std::int64_t seek_window_ms = 1000;
constexpr double default_frame_ms = 40.0;

float to_db(float linear) noexcept
{
	return linear > 0.0f ? 20.0f * std::log10(linear) : -std::numeric_limits<float>::infinity();
}

void store_max(std::atomic<float> &target, float value) noexcept
{
	float current = target.load(std::memory_order_relaxed);
	while (value > current && !target.compare_exchange_weak(current, value, std::memory_order_relaxed)) {
	}
}

#ifdef _WIN32
// Resolves OBS's "default" audio device id to the actual endpoint id.
std::string default_render_device_id()
{
	std::string id;
	const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	IMMDeviceEnumerator *enumerator = nullptr;
	if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
				       reinterpret_cast<void **>(&enumerator)))) {
		IMMDevice *device = nullptr;
		if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device))) {
			LPWSTR wide = nullptr;
			if (SUCCEEDED(device->GetId(&wide)) && wide) {
				id = QString::fromWCharArray(wide).toStdString();
				CoTaskMemFree(wide);
			}
			device->Release();
		}
		enumerator->Release();
	}
	if (SUCCEEDED(init))
		CoUninitialize();
	return id;
}
#else
std::string default_render_device_id()
{
	return {};
}
#endif

struct CaptureSource {
	std::string name;
	std::string kind; // "device" or "process"
	std::string device_id;
	std::string window;
};

bool collect_capture_source(void *param, obs_source_t *source)
{
	auto *list = static_cast<std::vector<CaptureSource> *>(param);
	const char *id = obs_source_get_unversioned_id(source);
	if (!id)
		return true;
	const std::string type(id);
	if (type != "wasapi_output_capture" && type != "wasapi_process_output_capture" &&
	    type != "pulse_output_capture" && type != "coreaudio_output_capture")
		return true;

	obs_data_t *settings = obs_source_get_settings(source);
	CaptureSource capture;
	capture.name = obs_source_get_name(source) ? obs_source_get_name(source) : "";
	capture.kind = type == "wasapi_process_output_capture" ? "process" : "device";
	capture.device_id = obs_data_get_string(settings, "device_id");
	capture.window = obs_data_get_string(settings, "window");
	obs_data_release(settings);
	list->push_back(std::move(capture));
	return true;
}

} // namespace

PreviewEngine::PreviewEngine(QObject *parent) : QObject(parent)
{
	volmeter_ = obs_volmeter_create(OBS_FADER_LOG);
	obs_volmeter_add_callback(volmeter_, handle_volmeter, this);

	// Read-only tap on programme track 1, used to show that preview audio is
	// not part of the programme mix.
	if (audio_t *audio = obs_get_audio())
		programme_tap_connected_ = audio_output_connect(audio, 0, nullptr, handle_programme_audio, this);

	timer_ = new QTimer(this);
	connect(timer_, &QTimer::timeout, this, &PreviewEngine::tick);
	timer_->start(tick_interval_ms);
}

PreviewEngine::~PreviewEngine()
{
	unload();
	if (programme_tap_connected_) {
		if (audio_t *audio = obs_get_audio())
			audio_output_disconnect(audio, 0, handle_programme_audio, this);
	}
	obs_volmeter_remove_callback(volmeter_, handle_volmeter, this);
	obs_volmeter_destroy(volmeter_);
}

void PreviewEngine::load(const core::MediaAsset &asset)
{
	unload();
	asset_ = asset;

	obs_data_t *settings = obs_data_create();
	const char *type = nullptr;
	if (asset.kind == core::MediaKind::image) {
		type = "image_source";
		obs_data_set_string(settings, "file", asset.path.c_str());
	} else {
		type = "ffmpeg_source";
		obs_data_set_bool(settings, "is_local_file", true);
		obs_data_set_string(settings, "local_file", asset.path.c_str());
		obs_data_set_bool(settings, "looping", false);
		obs_data_set_bool(settings, "restart_on_activate", false);
		obs_data_set_bool(settings, "close_when_inactive", false);
	}

	source_ = obs_source_create_private(type, preview_source_name, settings);
	obs_data_release(settings);
	if (!source_) {
		set_state(State::error);
		return;
	}

	obs_source_set_monitoring_type(source_,
				       monitoring_ ? OBS_MONITORING_TYPE_MONITOR_ONLY : OBS_MONITORING_TYPE_NONE);
	obs_source_set_volume(source_, 0.0f); // silent until positioned at Mark In
	obs_source_inc_showing(source_);
	obs_volmeter_attach_source(volmeter_, source_);
	signal_handler_connect(obs_source_get_signal_handler(source_), "media_ended", handle_media_ended, this);

	emit source_changed(source_);

	if (is_image()) {
		obs_source_set_volume(source_, volume_);
		image_offset_ms_ = 0;
		image_clock_.invalidate();
		set_state(State::paused);
	} else {
		opening_ = true;
		open_polls_ = 0;
		play_after_open_ = false;
		set_state(State::loading);
	}
}

void PreviewEngine::unload()
{
	opening_ = false;
	play_after_open_ = false;
	seek_.reset();
	if (source_) {
		emit source_changed(nullptr);
		signal_handler_disconnect(obs_source_get_signal_handler(source_), "media_ended", handle_media_ended,
					  this);
		obs_volmeter_detach_source(volmeter_);
		obs_source_media_stop(source_);
		obs_source_dec_showing(source_);
		obs_source_release(source_);
		source_ = nullptr;
	}
	asset_.reset();
	set_state(State::empty);
}

void PreviewEngine::update_asset(const core::MediaAsset &asset)
{
	if (asset_ && asset_->id == asset.id) {
		asset_ = asset;
		emit state_changed(); // marks or image duration may have changed
	}
}

bool PreviewEngine::is_image() const noexcept
{
	return asset_ && asset_->kind == core::MediaKind::image;
}

std::int64_t PreviewEngine::mark_in() const noexcept
{
	return asset_ ? asset_->mark_in_ms : 0;
}

std::optional<std::int64_t> PreviewEngine::mark_out() const noexcept
{
	return asset_ ? asset_->mark_out_ms : std::nullopt;
}

// OBS media sources process seeks on their own thread and can drop a seek
// that arrives together with a restart, and they only report the new position
// once frames are decoded. So a seek is made while playing muted, confirmed by
// reading the position back, and repeated if it was lost.
void PreviewEngine::begin_seek(std::int64_t target_ms, bool pause_after)
{
	obs_source_set_volume(source_, 0.0f);
	const obs_media_state media = obs_source_media_get_state(source_);
	if (media == OBS_MEDIA_STATE_PAUSED)
		obs_source_media_play_pause(source_, false);
	else if (media != OBS_MEDIA_STATE_PLAYING)
		obs_source_media_restart(source_);
	obs_source_media_set_time(source_, target_ms);
	seek_ = PendingSeek{target_ms, pause_after, 0, 1};
}

void PreviewEngine::finish_seek(bool reached)
{
	if (!seek_)
		return;
	const bool pause_after = seek_->pause_after;
	seek_.reset();
	if (pause_after || !reached) {
		obs_source_media_play_pause(source_, true);
		set_state(reached ? State::paused : State::error);
	}
	obs_source_set_volume(source_, volume_);
}

void PreviewEngine::play()
{
	if (!source_)
		return;
	if (is_image()) {
		if (state_ == State::ended || state_ == State::stopped)
			image_offset_ms_ = 0;
		image_clock_.restart();
		set_state(State::playing);
		return;
	}
	if (opening_) {
		play_after_open_ = true;
		return;
	}
	if (seek_) {
		seek_->pause_after = false;
		set_state(State::playing);
		return;
	}
	const auto out = mark_out();
	if (state_ == State::ended || state_ == State::stopped || (out && position_ms() >= *out)) {
		restart();
		return;
	}
	obs_source_media_play_pause(source_, false);
	set_state(State::playing);
}

void PreviewEngine::pause()
{
	if (!source_)
		return;
	if (is_image()) {
		if (state_ == State::playing) {
			image_offset_ms_ += image_clock_.elapsed();
			image_clock_.invalidate();
		}
		set_state(State::paused);
		return;
	}
	if (opening_) {
		play_after_open_ = false;
		return;
	}
	if (seek_) {
		seek_->pause_after = true;
		set_state(State::paused);
		return;
	}
	obs_source_media_play_pause(source_, true);
	set_state(State::paused);
}

void PreviewEngine::toggle_play()
{
	if (state_ == State::playing || (opening_ && play_after_open_))
		pause();
	else
		play();
}

void PreviewEngine::stop()
{
	if (!source_)
		return;
	if (is_image()) {
		image_offset_ms_ = 0;
		image_clock_.invalidate();
		set_state(State::stopped);
		return;
	}
	opening_ = false;
	play_after_open_ = false;
	seek_.reset();
	obs_source_media_stop(source_);
	obs_source_set_volume(source_, volume_);
	set_state(State::stopped);
}

void PreviewEngine::restart()
{
	if (!source_)
		return;
	if (is_image()) {
		image_offset_ms_ = 0;
		image_clock_.restart();
		set_state(State::playing);
		return;
	}
	if (opening_) {
		play_after_open_ = true;
		return;
	}
	begin_seek(mark_in(), false);
	set_state(State::playing);
}

void PreviewEngine::seek(std::int64_t position_ms)
{
	if (!source_)
		return;
	const std::int64_t duration = duration_ms();
	position_ms = std::max<std::int64_t>(0, duration > 0 ? std::min(position_ms, duration) : position_ms);

	if (is_image()) {
		image_offset_ms_ = position_ms;
		if (image_clock_.isValid())
			image_clock_.restart();
		return;
	}
	if (opening_)
		return;
	if (seek_) {
		seek_->target_ms = position_ms;
		seek_->ticks = 0;
		obs_source_media_set_time(source_, position_ms);
		return;
	}
	if (state_ == State::playing) {
		obs_source_media_set_time(source_, position_ms);
		return;
	}
	// Paused, stopped or ended: go there and stay paused.
	begin_seek(position_ms, true);
	if (state_ != State::paused)
		set_state(State::paused);
}

void PreviewEngine::step(int frames)
{
	if (!source_ || is_image())
		return;
	if (state_ == State::playing)
		pause();
	const double fps = asset_ ? asset_->metadata.frame_rate : 0.0;
	const double frame_ms = fps > 1.0 ? 1000.0 / fps : default_frame_ms;
	seek(position_ms() + static_cast<std::int64_t>(std::lround(frames * frame_ms)));
}

std::int64_t PreviewEngine::position_ms() const
{
	if (!source_)
		return 0;
	if (is_image()) {
		const std::int64_t elapsed = image_clock_.isValid() ? image_clock_.elapsed() : 0;
		return std::min(image_offset_ms_ + elapsed, duration_ms());
	}
	if (opening_)
		return mark_in();
	if (seek_)
		return seek_->target_ms;
	if (state_ == State::stopped)
		return 0;
	return std::max<std::int64_t>(0, obs_source_media_get_time(source_));
}

std::int64_t PreviewEngine::duration_ms() const
{
	if (!source_ || !asset_)
		return 0;
	if (is_image())
		return asset_->image_duration_ms;
	const std::int64_t duration = obs_source_media_get_duration(source_);
	return duration > 0 ? duration : asset_->metadata.duration_ms;
}

void PreviewEngine::set_volume(float multiplier)
{
	volume_ = std::clamp(multiplier, 0.0f, 1.0f);
	if (source_ && !opening_ && !seek_)
		obs_source_set_volume(source_, volume_);
}

MonitoringCheck PreviewEngine::check_monitoring_safety()
{
	const char *monitor_name = nullptr;
	const char *monitor_id = nullptr;
	obs_get_audio_monitoring_device(&monitor_name, &monitor_id);
	const std::string default_id = default_render_device_id();
	auto resolve = [&default_id](const std::string &id) {
		return (id.empty() || id == "default") ? default_id : id;
	};
	const std::string monitor = resolve(monitor_id ? monitor_id : "default");

	std::vector<CaptureSource> captures;
	obs_enum_sources(collect_capture_source, &captures);
	for (uint32_t channel = 1; channel <= 6; ++channel) {
		if (obs_source_t *source = obs_get_output_source(channel)) {
			collect_capture_source(&captures, source);
			obs_source_release(source);
		}
	}

	for (const CaptureSource &capture : captures) {
		if (capture.kind == "process") {
			if (ui::from_utf8(capture.window).contains("obs64.exe", Qt::CaseInsensitive) ||
			    ui::from_utf8(capture.window).contains("obs.exe", Qt::CaseInsensitive))
				return {false, ui::text("PlayoutForge.Preview.Unsafe.Process")
						       .arg(ui::from_utf8(capture.name))};
			continue;
		}
		const std::string captured = resolve(capture.device_id);
		if (monitor.empty() || captured.empty() || captured == monitor)
			return {false, ui::text("PlayoutForge.Preview.Unsafe.Device")
					       .arg(ui::from_utf8(capture.name),
						    QString::fromUtf8(monitor_name ? monitor_name : "Default"))};
	}
	return {true, {}};
}

core::Result<void> PreviewEngine::set_monitoring(bool enabled)
{
	if (enabled) {
		const MonitoringCheck check = check_monitoring_safety();
		if (!check.safe)
			return core::make_error(core::ErrorCode::invalid_argument, ui::to_utf8(check.reason));
	}
	monitoring_ = enabled;
	if (source_)
		obs_source_set_monitoring_type(source_,
					       enabled ? OBS_MONITORING_TYPE_MONITOR_ONLY : OBS_MONITORING_TYPE_NONE);
	return {};
}

float PreviewEngine::take_preview_peak() noexcept
{
	return to_db(preview_peak_.exchange(0.0f));
}

float PreviewEngine::take_programme_peak() noexcept
{
	return to_db(programme_peak_.exchange(0.0f));
}

bool PreviewEngine::isolated() const
{
	// "Active" means the source is shown on the programme output.
	return !source_ || !obs_source_active(source_);
}

void PreviewEngine::set_state(State state)
{
	if (state_ == state)
		return;
	state_ = state;
	emit state_changed();
}

void PreviewEngine::tick()
{
	if (monitoring_ && ++ticks_ % safety_check_every_ticks == 0) {
		const MonitoringCheck check = check_monitoring_safety();
		if (!check.safe) {
			(void)set_monitoring(false);
			emit monitoring_blocked(check.reason);
		}
	}

	if (!source_)
		return;

	if (is_image()) {
		if (state_ == State::playing && position_ms() >= duration_ms()) {
			if (loop_) {
				restart();
			} else {
				image_offset_ms_ = duration_ms();
				image_clock_.invalidate();
				set_state(State::ended);
			}
		}
		return;
	}

	const obs_media_state media = obs_source_media_get_state(source_);
	if (media == OBS_MEDIA_STATE_ERROR) {
		opening_ = false;
		seek_.reset();
		obs_source_set_volume(source_, volume_);
		set_state(State::error);
		return;
	}

	const bool opened = obs_source_media_get_duration(source_) > 0 &&
			    (media == OBS_MEDIA_STATE_PLAYING || media == OBS_MEDIA_STATE_PAUSED);
	if (opening_) {
		if (opened) {
			opening_ = false;
			const bool play_now = play_after_open_;
			play_after_open_ = false;
			begin_seek(mark_in(), !play_now);
			set_state(play_now ? State::playing : State::paused);
		} else if (++open_polls_ > max_open_polls) {
			opening_ = false;
			set_state(State::error);
		}
		return;
	}

	if (seek_) {
		++seek_->ticks;
		if (!opened) {
			if (media == OBS_MEDIA_STATE_ENDED && seek_->ticks > seek_retry_ticks) {
				// The target was at or past the end of the media.
				seek_.reset();
				obs_source_set_volume(source_, volume_);
				set_state(State::ended);
			} else if (seek_->ticks > max_open_polls) {
				finish_seek(false);
			}
			return;
		}
		const std::int64_t time = obs_source_media_get_time(source_);
		const std::int64_t target = seek_->target_ms;
		if (seek_->ticks >= 2 && time >= target - seek_tolerance_ms && time <= target + seek_window_ms) {
			finish_seek(true);
		} else if (seek_->ticks > max_open_polls) {
			// Could not get closer (for example a file without seekable
			// keyframes near the target): stay where the media is.
			finish_seek(true);
		} else if (seek_->ticks % seek_retry_ticks == 0 &&
			   (time > target + seek_window_ms || seek_->attempts < max_seek_attempts)) {
			// Re-issue seeks that OBS dropped. Once a few seeks have landed
			// before the target (the nearest keyframe), keep playing muted
			// until the media reaches it instead.
			++seek_->attempts;
			obs_source_media_set_time(source_, target);
		}
		return;
	}

	if (state_ == State::playing) {
		if (const auto out = mark_out(); out && position_ms() >= *out) {
			if (loop_) {
				begin_seek(mark_in(), false);
			} else {
				obs_source_media_play_pause(source_, true);
				set_state(State::ended);
			}
		}
	}
}

void PreviewEngine::on_media_ended()
{
	if (!source_ || is_image() || seek_ || opening_)
		return;
	if (loop_ && state_ == State::playing) {
		restart();
		return;
	}
	set_state(State::ended);
}

void PreviewEngine::handle_media_ended(void *data, calldata_t *)
{
	auto *self = static_cast<PreviewEngine *>(data);
	QMetaObject::invokeMethod(self, [self] { self->on_media_ended(); }, Qt::QueuedConnection);
}

void PreviewEngine::handle_volmeter(void *data, const float *, const float peak[], const float *)
{
	auto *self = static_cast<PreviewEngine *>(data);
	float loudest = -std::numeric_limits<float>::infinity();
	for (int channel = 0; channel < MAX_AUDIO_CHANNELS; ++channel)
		loudest = std::max(loudest, peak[channel]);
	if (std::isfinite(loudest))
		store_max(self->preview_peak_, std::pow(10.0f, loudest / 20.0f));
}

void PreviewEngine::handle_programme_audio(void *data, size_t, audio_data *audio)
{
	auto *self = static_cast<PreviewEngine *>(data);
	const size_t channels = audio_output_get_channels(obs_get_audio());
	float loudest = 0.0f;
	for (size_t channel = 0; channel < channels && channel < MAX_AV_PLANES; ++channel) {
		const auto *samples = reinterpret_cast<const float *>(audio->data[channel]);
		if (!samples)
			continue;
		for (uint32_t i = 0; i < audio->frames; ++i)
			loudest = std::max(loudest, std::fabs(samples[i]));
	}
	store_max(self->programme_peak_, loudest);
}

} // namespace playoutforge
