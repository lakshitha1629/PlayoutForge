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

#include <playoutforge/core/item_transport.hpp>

namespace playoutforge::core {

namespace {

constexpr int timeout_ticks = 10'000 / ItemTransport::tick_interval_ms;
constexpr int restart_settle_ticks = 400 / ItemTransport::tick_interval_ms;
constexpr int seek_retry_ticks = 160 / ItemTransport::tick_interval_ms;
constexpr int max_seek_attempts = 3;
constexpr std::int64_t near_start_ms = 1000;
constexpr std::int64_t seek_window_ms = 1000;

} // namespace

void ItemTransport::start(const Range &range)
{
	range_ = range;
	start_ms_ = range.mark_in_ms;
	if (range.resume_ms && *range.resume_ms > range.mark_in_ms &&
	    (!range.mark_out_ms || *range.resume_ms < *range.mark_out_ms))
		start_ms_ = *range.resume_ms;
	phase_ = Phase::opening;
	ticks_ = 0;
	attempts_ = 0;
}

ItemTransport::Action ItemTransport::tick(const Reading &reading)
{
	if (phase_ == Phase::idle)
		return Action::none;

	if (phase_ == Phase::opening) {
		++ticks_;
		if (reading.duration_ms <= 0 && reading.position_ms <= 0) {
			if (ticks_ < timeout_ticks)
				return Action::none;
			phase_ = Phase::idle;
			return Action::fail;
		}
		// When the same file is played again, the old position is still
		// reported until the media thread has handled the restart.
		if (reading.position_ms > near_start_ms && ticks_ < restart_settle_ticks)
			return Action::none;

		// The file can be shorter than when the marks were set.
		if (reading.duration_ms > 0) {
			if (start_ms_ >= reading.duration_ms)
				start_ms_ = range_.mark_in_ms;
			if (start_ms_ >= reading.duration_ms)
				start_ms_ = 0;
		}
		ticks_ = 0;
		if (start_ms_ <= 0) {
			phase_ = Phase::playing;
			return Action::reveal;
		}
		phase_ = Phase::seeking;
		attempts_ = 1;
		last_position_ms_ = reading.position_ms;
		stalled_ticks_ = 0;
		return Action::seek;
	}

	if (phase_ == Phase::seeking) {
		++ticks_;
		const std::int64_t position = reading.position_ms;
		const bool reached = ticks_ >= 2 && position >= start_ms_ && position <= start_ms_ + seek_window_ms;
		// The keyframe before the start point can be far away. Wait as long as
		// the media is playing towards it, but show media that cannot be
		// positioned where it is rather than leaving the programme empty.
		const bool approaching = position > last_position_ms_ && position < start_ms_;
		stalled_ticks_ = approaching ? 0 : stalled_ticks_ + 1;
		last_position_ms_ = position;
		if (reached || stalled_ticks_ > timeout_ticks) {
			phase_ = Phase::playing;
			return Action::reveal;
		}
		// Repeat seeks that were lost. Once a few have landed before the
		// target, let the media play forward to it instead.
		if (ticks_ % seek_retry_ticks == 0 &&
		    (position > start_ms_ + seek_window_ms || attempts_ < max_seek_attempts)) {
			++attempts_;
			return Action::seek;
		}
		return Action::none;
	}

	if (range_.mark_out_ms && reading.position_ms >= *range_.mark_out_ms) {
		phase_ = Phase::idle;
		return Action::finish;
	}
	return Action::none;
}

} // namespace playoutforge::core
