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

#include <playoutforge/core/retry_policy.hpp>

#include <algorithm>

namespace playoutforge::core {

std::optional<std::chrono::seconds> RetryPolicy::on_failure(clock::time_point now)
{
	// A failure after a long stable run starts a fresh series of attempts.
	if (last_success_ && now - *last_success_ >= config_.stable_after)
		attempts_ = 0;
	last_success_.reset();

	if (attempts_ >= config_.max_attempts)
		return std::nullopt;

	// Doubling, capped: 5s, 10s, 20s, ... up to max_delay. The shift is
	// bounded so it cannot overflow for large attempt counts.
	const int shift = std::min(attempts_, 16);
	const auto delay = std::min(config_.initial_delay * (1LL << shift), config_.max_delay);
	++attempts_;
	return std::chrono::duration_cast<std::chrono::seconds>(delay);
}

void RetryPolicy::on_success(clock::time_point now) noexcept
{
	last_success_ = now;
}

void RetryPolicy::reset() noexcept
{
	attempts_ = 0;
	last_success_.reset();
}

} // namespace playoutforge::core
