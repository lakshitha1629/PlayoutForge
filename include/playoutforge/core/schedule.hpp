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

#include <playoutforge/core/result.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace playoutforge::core {

using sys_seconds = std::chrono::sys_seconds;

enum class ScheduleAction { start_playlist, stop_playback, start_streaming, stop_streaming, switch_scene };
enum class Recurrence { once, daily, weekly };

std::string_view to_string(ScheduleAction action) noexcept;
std::optional<ScheduleAction> schedule_action_from_string(std::string_view text) noexcept;
std::string_view to_string(Recurrence recurrence) noexcept;
std::optional<Recurrence> recurrence_from_string(std::string_view text) noexcept;

// Weekday bit for ScheduleEvent::weekdays (Sunday = bit 0 ... Saturday = bit 6).
constexpr std::uint8_t weekday_bit(std::chrono::weekday day) noexcept
{
	return static_cast<std::uint8_t>(1u << day.c_encoding());
}

// A scheduled action. Times are wall-clock times in the scheduler's time zone,
// so "18:00 daily" stays at 18:00 across daylight-saving changes.
struct ScheduleEvent {
	std::string id;
	std::string name;
	bool enabled = true;
	ScheduleAction action = ScheduleAction::start_playlist;
	std::string scene_name; // only for switch_scene
	Recurrence recurrence = Recurrence::once;
	// For `once`: the day it runs. For repeating events: the first day it may run.
	std::chrono::year_month_day date{std::chrono::year{2026}, std::chrono::January, std::chrono::day{1}};
	std::chrono::seconds time_of_day{0};
	std::uint8_t weekdays = 0; // only for weekly

	friend bool operator==(const ScheduleEvent &, const ScheduleEvent &) = default;
};

// Checks an event for problems a user could have entered.
Result<void> validate(const ScheduleEvent &event);

struct FiredEvent {
	ScheduleEvent event;
	sys_seconds scheduled_time;
};

// Decides which events are due. The caller polls it with the current time
// (for example once per second); each occurrence fires at most once.
//
// Missed events: an occurrence fires if it is at most `grace` old when
// polled. Older occurrences (OBS was closed, or the clock jumped forward) are
// skipped rather than replayed late. If the clock moves backwards, nothing
// fires twice.
class Scheduler {
public:
	explicit Scheduler(const std::chrono::time_zone *zone, std::chrono::seconds grace = std::chrono::minutes(5));

	void set_events(std::vector<ScheduleEvent> events);
	[[nodiscard]] const std::vector<ScheduleEvent> &events() const noexcept { return events_; }
	[[nodiscard]] const std::chrono::time_zone *zone() const noexcept { return zone_; }

	// Returns the occurrences due since the previous poll, oldest first.
	std::vector<FiredEvent> poll(sys_seconds now);

	// Occurrences at or before this time never fire. Persist the time of the
	// last poll that fired something and restore it at startup, so that a
	// restart within the grace period does not run an event twice.
	void set_handled_until(sys_seconds time) noexcept { handled_until_ = time; }
	[[nodiscard]] std::optional<sys_seconds> handled_until() const noexcept { return handled_until_; }

	// First occurrence of `event` strictly after `after`.
	[[nodiscard]] std::optional<sys_seconds> next_occurrence(const ScheduleEvent &event, sys_seconds after) const;
	// The enabled event that runs next after `after`, with its time.
	[[nodiscard]] std::optional<FiredEvent> next_due(sys_seconds after) const;

private:
	[[nodiscard]] bool runs_on(const ScheduleEvent &event, std::chrono::local_days day) const noexcept;
	[[nodiscard]] sys_seconds occurrence_on(const ScheduleEvent &event, std::chrono::local_days day) const;

	const std::chrono::time_zone *zone_;
	std::chrono::seconds grace_;
	std::vector<ScheduleEvent> events_;
	std::optional<sys_seconds> last_poll_;
	std::optional<sys_seconds> handled_until_;
	std::set<std::pair<std::string, std::int64_t>> fired_;
};

inline constexpr int schedule_format_version = 1;

std::string serialize_schedule(const std::vector<ScheduleEvent> &events);
Result<std::vector<ScheduleEvent>> deserialize_schedule(std::string_view json);
Result<void> save_schedule(const std::filesystem::path &file, const std::vector<ScheduleEvent> &events);
Result<std::vector<ScheduleEvent>> load_schedule(const std::filesystem::path &file);

} // namespace playoutforge::core
