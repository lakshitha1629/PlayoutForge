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

#include <playoutforge/core/item_transport.hpp>
#include <playoutforge/core/logger.hpp>
#include <playoutforge/core/playlist.hpp>

#include <QElapsedTimer>
#include <QObject>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>

class QTimer;

struct obs_source;
typedef struct obs_source obs_source_t;
struct calldata;
typedef struct calldata calldata_t;
struct audio_data;
struct gs_texture_render;
typedef struct gs_texture_render gs_texrender_t;

namespace playoutforge {

// One playlist item opened in its own private OBS media source.
//
// A clip opens and positions itself off air, then waits, paused on its first
// frame, until take() is called. After take() it goes on air as soon as it is
// ready. It ends itself at Mark Out, at the end of the file or after the image
// duration, and keeps its last picture until shutdown().
//
// All methods must be called from the OBS UI thread, and the signals are
// emitted there.
class MediaClip final : public QObject {
	Q_OBJECT

public:
	MediaClip(const core::MediaItem &item, std::optional<std::int64_t> resume_ms, const core::Logger &logger,
		  QObject *parent);
	~MediaClip() override;

	// Opens the media. Returns false if OBS could not create a media source.
	bool open();
	// Puts the clip on air, with its audio going to `output`. The output must
	// stay valid until shutdown().
	void take(obs_source_t *output);
	void pause();
	void resume();
	// Takes the clip off air but keeps its current picture.
	void freeze();
	// Releases the OBS source. Safe to call repeatedly.
	void shutdown() noexcept;

	[[nodiscard]] const core::MediaItem &item() const noexcept { return item_; }
	[[nodiscard]] obs_source_t *source() const noexcept { return source_; }
	[[nodiscard]] bool on_air() const noexcept { return on_air_; }
	// The media could not be opened, or ended before it was taken.
	[[nodiscard]] bool unusable() const noexcept { return over_; }

	// Position within the part that plays. Not available while the file is opening.
	struct Progress {
		std::int64_t position_ms;
		std::int64_t duration_ms;
		std::int64_t file_position_ms;
	};
	[[nodiscard]] std::optional<Progress> progress() const;

signals:
	void went_on_air();
	void finished();
	void failed();

private:
	enum class Type { timed, image, stream };

	void tick();
	void tick_timed();
	void go_on_air();
	void stand_by();
	void end(bool success);
	void on_media_ended();
	[[nodiscard]] bool has_picture() const;
	[[nodiscard]] std::int64_t image_position_ms() const;
	void set_hold(std::int64_t position_ms);
	static void handle_media_ended(void *data, calldata_t *params);
	static void handle_video_tick(void *data, float seconds);
	static void handle_audio(void *data, obs_source_t *source, const audio_data *audio, bool muted);

	const core::Logger &logger_;
	core::MediaItem item_;
	std::optional<std::int64_t> resume_ms_;
	Type type_ = Type::timed;
	obs_source_t *source_ = nullptr; // strong reference
	QTimer *timer_ = nullptr;
	core::ItemTransport transport_;

	bool seeked_ = false;
	bool at_start_ = false; // the start point was reached
	bool taken_ = false;
	bool on_air_ = false;
	bool paused_ = false; // by the user
	bool over_ = false;   // ended, failed or frozen: nothing more happens
	QElapsedTimer open_clock_;
	QElapsedTimer start_clock_; // since the start point was reached
	QElapsedTimer take_clock_;
	QElapsedTimer ended_clock_; // images only: since OBS reported the end
	// Images have no media clock: their position is measured here.
	QElapsedTimer image_clock_;
	std::int64_t image_offset_ms_ = 0;

	// Shared with the OBS render thread, which pauses the media when it
	// reaches hold_at_ms_ (-1 = never).
	std::mutex hold_mutex_;
	std::int64_t hold_at_ms_ = -1;
	bool held_ = false;
	gs_texrender_t *texrender_ = nullptr; // render thread only

	// Receives the audio while on air; read on the OBS media thread.
	obs_source_t *output_ = nullptr;
	std::atomic<obs_source_t *> audio_output_{nullptr};
	std::atomic<bool> audio_resync_{true};
	std::int64_t audio_offset_ns_ = 0; // media thread only
};

} // namespace playoutforge
