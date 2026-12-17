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

#include <cstdint>
#include <optional>

namespace playoutforge::core {

// Decides when an item on air must be positioned, shown and ended so that only
// the part between its marks is broadcast.
//
// Media sources open files and carry out seeks on their own thread: a seek made
// while a file is opening can be lost, and seeks land on the keyframe before
// the target. The item is therefore kept off air ("cueing") until the position
// read back has reached the start point.
//
// Call tick() at a steady rate (tick_interval_ms) while the media is not paused
// and carry out the returned action.
class ItemTransport {
public:
	static constexpr int tick_interval_ms = 20;

	struct Range {
		std::int64_t mark_in_ms = 0;
		std::optional<std::int64_t> mark_out_ms;
		// Where to start instead of Mark In (to resume after a restart).
		// Ignored when it lies outside the marks or the media.
		std::optional<std::int64_t> resume_ms;
	};

	struct Reading {
		std::int64_t position_ms = 0;
		std::int64_t duration_ms = 0; // 0 = not known (yet)
	};

	enum class Action {
		none,
		seek,   // move the media to start_ms()
		reveal, // the start point was reached: show and unmute the item
		finish, // Mark Out was reached
		fail,   // the media did not open
	};

	// Begins a new item. The media must have been (re)started just before.
	void start(const Range &range);
	void stop() noexcept { phase_ = Phase::idle; }
	Action tick(const Reading &reading);

	// True from start() until the item may be shown.
	[[nodiscard]] bool cueing() const noexcept { return phase_ == Phase::opening || phase_ == Phase::seeking; }
	[[nodiscard]] std::int64_t start_ms() const noexcept { return start_ms_; }

private:
	enum class Phase { idle, opening, seeking, playing };

	Phase phase_ = Phase::idle;
	Range range_;
	std::int64_t start_ms_ = 0;
	int ticks_ = 0;
	int attempts_ = 0;
	std::int64_t last_position_ms_ = 0;
	int stalled_ticks_ = 0;
};

} // namespace playoutforge::core
