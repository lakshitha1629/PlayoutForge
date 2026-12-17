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

#include "media-clip.hpp"

#include <playoutforge/core/logger.hpp>
#include <playoutforge/core/playback_controller.hpp>

#include <QObject>

#include <cstdint>
#include <optional>
#include <string>

namespace playoutforge {

// Plays media items through a dedicated OBS source ("PlayoutForge Player").
// The source is created on first use and added to the current scene, scaled to
// fit the canvas. An existing source with that name is reused, so users can
// position or filter it like any other source.
//
// Every item is opened in a MediaClip of its own. The item given to prepare()
// is opened ahead of time, and play() then switches to it directly. Until an
// item is ready, the last picture of the previous one stays on air.
//
// All methods must be called from the OBS UI thread, and the signals are
// emitted there.
class ObsMediaPlayer final : public QObject, public core::MediaPlayer {
	Q_OBJECT

public:
	explicit ObsMediaPlayer(const core::Logger &logger, QObject *parent = nullptr);
	~ObsMediaPlayer() override;

	core::Result<void> play(const core::MediaItem &item) override;
	void pause() override;
	void resume() override;
	void stop() override;

	// Opens the item that is expected to play next, or drops the prepared one
	// when null. Cheap to call repeatedly with the same item. Does nothing
	// until the current item is on air.
	void prepare(const core::MediaItem *item);

	// Makes the next play() of this item start at a position in the file
	// instead of its Mark In. Forgotten when another item is played first.
	void resume_at(std::string item_id, std::int64_t position_ms);

	[[nodiscard]] std::optional<MediaClip::Progress> progress() const;

	// Releases the OBS sources. Safe to call repeatedly.
	void release() noexcept;

signals:
	// The item reached its Mark Out, the end of the file or its image duration.
	void finished();
	// The item started but could not be opened.
	void failed();

private:
	struct ResumePoint {
		std::string item_id;
		std::int64_t position_ms;
	};

	core::Result<obs_source_t *> ensure_source();
	void on_clip_on_air(const MediaClip *clip);
	void release_clips() noexcept;
	static void retire(MediaClip *&clip) noexcept;

	const core::Logger &logger_;
	obs_source_t *source_ = nullptr; // strong reference

	// Children of this object; see retire().
	MediaClip *current_ = nullptr;
	MediaClip *next_ = nullptr;
	// Stays visible until current_ is on air.
	MediaClip *outgoing_ = nullptr;
	std::optional<ResumePoint> resume_point_;
};

} // namespace playoutforge
