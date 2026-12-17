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

#include <chrono>
#include <optional>

namespace playoutforge::core {

// Bounded exponential backoff for recovery actions such as restarting a
// failed stream. After `max_attempts` consecutive failures it gives up (a
// circuit breaker), so a broken setup is never retried forever. The count
// resets once the recovered service has stayed up for `stable_after`.
class RetryPolicy {
public:
	using clock = std::chrono::steady_clock;

	struct Config {
		int max_attempts = 5;
		std::chrono::seconds initial_delay{5};
		std::chrono::seconds max_delay{120};
		std::chrono::seconds stable_after{60};
	};

	RetryPolicy() = default;
	explicit RetryPolicy(Config config) : config_(config) {}

	void set_config(Config config) noexcept { config_ = config; }
	[[nodiscard]] const Config &config() const noexcept { return config_; }

	// Records a failure. Returns how long to wait before the next attempt,
	// or nothing when attempts are exhausted.
	std::optional<std::chrono::seconds> on_failure(clock::time_point now);
	// Records that the service is running again.
	void on_success(clock::time_point now) noexcept;
	void reset() noexcept;

	[[nodiscard]] int attempts() const noexcept { return attempts_; }
	[[nodiscard]] bool exhausted() const noexcept { return attempts_ >= config_.max_attempts; }

private:
	Config config_;
	int attempts_ = 0;
	std::optional<clock::time_point> last_success_;
};

} // namespace playoutforge::core
