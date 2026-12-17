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

#include <playoutforge/core/media_library.hpp>
#include <playoutforge/core/result.hpp>

#include <QElapsedTimer>
#include <QObject>
#include <QString>

#include <atomic>
#include <cstdint>
#include <optional>

class QTimer;

struct obs_source;
typedef struct obs_source obs_source_t;
struct obs_volmeter;
typedef struct obs_volmeter obs_volmeter_t;
struct calldata;
typedef struct calldata calldata_t;
struct audio_data;

namespace playoutforge {

struct MonitoringCheck {
	bool safe = false;
	QString reason;
};

// Plays one library asset for inspection, completely apart from the
// programme output:
//  - the source is private (it never appears in the Sources list) and is never
//    added to a scene or output channel, so OBS does not mix its audio or render
//    it into the programme;
//  - audio monitoring is off by default and can only be turned on when no audio
//    capture source in OBS would record the monitoring device.
//
// Everything runs on the UI thread except the meter callbacks.
class PreviewEngine final : public QObject {
	Q_OBJECT

public:
	enum class State { empty, loading, playing, paused, stopped, ended, error };

	explicit PreviewEngine(QObject *parent = nullptr);
	~PreviewEngine() override;

	// Loads the asset paused at its Mark In.
	void load(const core::MediaAsset &asset);
	void unload();
	// Applies changed marks or image duration of the loaded asset.
	void update_asset(const core::MediaAsset &asset);
	[[nodiscard]] const std::optional<core::MediaAsset> &asset() const noexcept { return asset_; }

	void play();
	void pause();
	void toggle_play();
	void stop();
	void restart();
	void seek(std::int64_t position_ms);
	// Moves by whole frames while paused (uses the frame rate from the metadata).
	void step(int frames);

	[[nodiscard]] State state() const noexcept { return state_; }
	[[nodiscard]] std::int64_t position_ms() const;
	[[nodiscard]] std::int64_t duration_ms() const;

	void set_loop(bool loop) noexcept { loop_ = loop; }
	[[nodiscard]] bool loop() const noexcept { return loop_; }
	void set_volume(float multiplier);

	// Turns preview audio monitoring on or off. Turning it on fails, with a
	// reason, when the monitoring device could be captured into the stream.
	core::Result<void> set_monitoring(bool enabled);
	[[nodiscard]] bool monitoring() const noexcept { return monitoring_; }
	static MonitoringCheck check_monitoring_safety();

	// Peak levels in dBFS since the previous call (-inf when silent).
	float take_preview_peak() noexcept;
	float take_programme_peak() noexcept;

	// True while the preview source is not part of the programme output.
	[[nodiscard]] bool isolated() const;
	[[nodiscard]] obs_source_t *source() const noexcept { return source_; }

signals:
	void source_changed(obs_source_t *source);
	void state_changed();
	// Monitoring was switched off because it became unsafe.
	void monitoring_blocked(const QString &reason);

private:
	void tick();
	void set_state(State state);
	void begin_seek(std::int64_t target_ms, bool pause_after);
	void finish_seek(bool reached);
	void on_media_ended();
	[[nodiscard]] std::int64_t mark_in() const noexcept;
	[[nodiscard]] std::optional<std::int64_t> mark_out() const noexcept;
	[[nodiscard]] bool is_image() const noexcept;

	static void handle_media_ended(void *data, calldata_t *params);
	static void handle_volmeter(void *data, const float magnitude[], const float peak[], const float input_peak[]);
	static void handle_programme_audio(void *data, size_t mix_idx, audio_data *audio);

	obs_source_t *source_ = nullptr;
	obs_volmeter_t *volmeter_ = nullptr;
	std::optional<core::MediaAsset> asset_;
	State state_ = State::empty;
	bool loop_ = false;
	bool monitoring_ = false;
	float volume_ = 1.0f;
	// A seek in progress; see begin_seek().
	struct PendingSeek {
		std::int64_t target_ms = 0;
		bool pause_after = false;
		int ticks = 0;
		int attempts = 0;
	};
	std::optional<PendingSeek> seek_;
	bool opening_ = false; // waiting for the media to open after load()
	int open_polls_ = 0;
	bool play_after_open_ = false;
	QTimer *timer_ = nullptr;
	int ticks_ = 0;

	// Images have no media clock: their position is simulated.
	QElapsedTimer image_clock_;
	std::int64_t image_offset_ms_ = 0;

	std::atomic<float> preview_peak_{0.0f};   // linear
	std::atomic<float> programme_peak_{0.0f}; // linear
	bool programme_tap_connected_ = false;
};

} // namespace playoutforge
