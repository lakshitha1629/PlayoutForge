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

#include <playoutforge/core/schedule.hpp>

#include "file_io.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>

namespace playoutforge::core {

namespace {

using namespace std::chrono;
using json = nlohmann::json;

constexpr seconds seconds_per_day{24 * 60 * 60};
// A weekly event recurs within 7 days; one extra day covers time-zone offsets.
constexpr int max_days_to_next_occurrence = 8;

Error parse_error(std::string message)
{
	return make_error(ErrorCode::parse_error, std::move(message));
}

std::string format_date(const year_month_day &date)
{
	char buffer[16];
	std::snprintf(buffer, sizeof(buffer), "%04d-%02u-%02u", static_cast<int>(date.year()),
		      static_cast<unsigned>(date.month()), static_cast<unsigned>(date.day()));
	return buffer;
}

std::optional<year_month_day> parse_date(const std::string &text)
{
	int y = 0;
	unsigned m = 0, d = 0;
	char extra = 0;
	if (std::sscanf(text.c_str(), "%4d-%2u-%2u%c", &y, &m, &d, &extra) != 3)
		return std::nullopt;
	const year_month_day date{year{y}, month{m}, day{d}};
	if (!date.ok())
		return std::nullopt;
	return date;
}

std::string format_time_of_day(seconds time)
{
	const auto total = time.count();
	char buffer[16];
	std::snprintf(buffer, sizeof(buffer), "%02lld:%02lld:%02lld", static_cast<long long>(total / 3600),
		      static_cast<long long>((total / 60) % 60), static_cast<long long>(total % 60));
	return buffer;
}

std::optional<seconds> parse_time_of_day(const std::string &text)
{
	unsigned h = 0, m = 0, s = 0;
	char extra = 0;
	if (std::sscanf(text.c_str(), "%2u:%2u:%2u%c", &h, &m, &s, &extra) != 3)
		return std::nullopt;
	if (h > 23 || m > 59 || s > 59)
		return std::nullopt;
	return hours{h} + minutes{m} + seconds{s};
}

} // namespace

std::string_view to_string(ScheduleAction action) noexcept
{
	switch (action) {
	case ScheduleAction::start_playlist:
		return "start_playlist";
	case ScheduleAction::stop_playback:
		return "stop_playback";
	case ScheduleAction::start_streaming:
		return "start_streaming";
	case ScheduleAction::stop_streaming:
		return "stop_streaming";
	case ScheduleAction::switch_scene:
		return "switch_scene";
	}
	return "start_playlist";
}

std::optional<ScheduleAction> schedule_action_from_string(std::string_view text) noexcept
{
	for (ScheduleAction action :
	     {ScheduleAction::start_playlist, ScheduleAction::stop_playback, ScheduleAction::start_streaming,
	      ScheduleAction::stop_streaming, ScheduleAction::switch_scene}) {
		if (to_string(action) == text)
			return action;
	}
	return std::nullopt;
}

std::string_view to_string(Recurrence recurrence) noexcept
{
	switch (recurrence) {
	case Recurrence::once:
		return "once";
	case Recurrence::daily:
		return "daily";
	case Recurrence::weekly:
		return "weekly";
	}
	return "once";
}

std::optional<Recurrence> recurrence_from_string(std::string_view text) noexcept
{
	for (Recurrence recurrence : {Recurrence::once, Recurrence::daily, Recurrence::weekly}) {
		if (to_string(recurrence) == text)
			return recurrence;
	}
	return std::nullopt;
}

Result<void> validate(const ScheduleEvent &event)
{
	if (event.id.empty())
		return make_error(ErrorCode::invalid_argument, "event id is empty");
	if (!event.date.ok())
		return make_error(ErrorCode::invalid_argument, "event date is invalid");
	if (event.time_of_day < seconds{0} || event.time_of_day >= seconds_per_day)
		return make_error(ErrorCode::invalid_argument, "event time of day is out of range");
	if (event.recurrence == Recurrence::weekly && (event.weekdays & 0x7F) == 0)
		return make_error(ErrorCode::invalid_argument, "a weekly event needs at least one weekday");
	if (event.action == ScheduleAction::switch_scene && event.scene_name.empty())
		return make_error(ErrorCode::invalid_argument, "a scene switch needs a scene name");
	return {};
}

Scheduler::Scheduler(const time_zone *zone, seconds grace) : zone_(zone), grace_(grace) {}

void Scheduler::set_events(std::vector<ScheduleEvent> events)
{
	events_ = std::move(events);
}

bool Scheduler::runs_on(const ScheduleEvent &event, local_days day) const noexcept
{
	const local_days first{event.date};
	switch (event.recurrence) {
	case Recurrence::once:
		return day == first;
	case Recurrence::daily:
		return day >= first;
	case Recurrence::weekly:
		return day >= first && (event.weekdays & weekday_bit(weekday{day})) != 0;
	}
	return false;
}

sys_seconds Scheduler::occurrence_on(const ScheduleEvent &event, local_days day) const
{
	// `earliest` resolves both DST cases deterministically: a time skipped by
	// a spring-forward runs at the transition instant, and a time repeated by
	// a fall-back runs once, at its first occurrence.
	return zone_->to_sys(local_seconds{day} + event.time_of_day, choose::earliest);
}

std::vector<FiredEvent> Scheduler::poll(sys_seconds now)
{
	std::vector<FiredEvent> due;

	if (last_poll_ && now < *last_poll_) {
		// Clock moved backwards: remember the new position, fire nothing now.
		last_poll_ = now;
		return due;
	}

	const sys_seconds window_start = std::max(last_poll_.value_or(now - grace_), now - grace_);
	last_poll_ = now;

	const local_days first_day = floor<days>(zone_->to_local(window_start)) - days{1};
	const local_days last_day = floor<days>(zone_->to_local(now)) + days{1};

	for (const ScheduleEvent &event : events_) {
		if (!event.enabled || !validate(event))
			continue;
		for (local_days day = first_day; day <= last_day; day += days{1}) {
			if (!runs_on(event, day))
				continue;
			const sys_seconds when = occurrence_on(event, day);
			// The window is inclusive at both ends; fired_ prevents an
			// occurrence on the boundary from firing in two polls.
			if (when < window_start || when > now)
				continue;
			if (handled_until_ && when <= *handled_until_)
				continue;
			if (fired_.emplace(event.id, when.time_since_epoch().count()).second)
				due.push_back({event, when});
		}
	}

	// Forget fired occurrences that can no longer be due again.
	const auto horizon = (now - seconds_per_day * 2).time_since_epoch().count();
	std::erase_if(fired_, [horizon](const auto &entry) { return entry.second < horizon; });

	if (!due.empty())
		handled_until_ = std::max(handled_until_.value_or(now), now);

	std::stable_sort(due.begin(), due.end(),
			 [](const FiredEvent &a, const FiredEvent &b) { return a.scheduled_time < b.scheduled_time; });
	return due;
}

std::optional<sys_seconds> Scheduler::next_occurrence(const ScheduleEvent &event, sys_seconds after) const
{
	if (!event.enabled || !validate(event))
		return std::nullopt;

	if (event.recurrence == Recurrence::once) {
		const sys_seconds when = occurrence_on(event, local_days{event.date});
		return when > after ? std::optional<sys_seconds>(when) : std::nullopt;
	}

	local_days day = std::max(floor<days>(zone_->to_local(after)) - days{1}, local_days{event.date});
	for (int i = 0; i <= max_days_to_next_occurrence + 1; ++i, day += days{1}) {
		if (!runs_on(event, day))
			continue;
		const sys_seconds when = occurrence_on(event, day);
		if (when > after)
			return when;
	}
	return std::nullopt;
}

std::optional<FiredEvent> Scheduler::next_due(sys_seconds after) const
{
	std::optional<FiredEvent> best;
	for (const ScheduleEvent &event : events_) {
		const auto when = next_occurrence(event, after);
		if (when && (!best || *when < best->scheduled_time))
			best = FiredEvent{event, *when};
	}
	return best;
}

std::string serialize_schedule(const std::vector<ScheduleEvent> &events)
{
	json list = json::array();
	for (const ScheduleEvent &event : events) {
		json weekdays = json::array();
		for (unsigned d = 0; d < 7; ++d) {
			if (event.weekdays & (1u << d))
				weekdays.push_back(d);
		}
		list.push_back({
			{"id", event.id},
			{"name", event.name},
			{"enabled", event.enabled},
			{"action", std::string(to_string(event.action))},
			{"scene", event.scene_name},
			{"recurrence", std::string(to_string(event.recurrence))},
			{"date", format_date(event.date)},
			{"time", format_time_of_day(event.time_of_day)},
			{"weekdays", std::move(weekdays)},
		});
	}
	return json{{"version", schedule_format_version}, {"events", std::move(list)}}.dump(2);
}

Result<std::vector<ScheduleEvent>> deserialize_schedule(std::string_view text)
{
	const json document = json::parse(text, nullptr, false);
	if (document.is_discarded() || !document.is_object())
		return parse_error("schedule file is not valid JSON");

	const auto version = document.find("version");
	if (version == document.end() || !version->is_number_integer() || version->get<int>() < 1 ||
	    version->get<int>() > schedule_format_version)
		return parse_error("unsupported schedule format version");

	const auto list = document.find("events");
	if (list == document.end() || !list->is_array())
		return parse_error("schedule file has no events array");

	std::vector<ScheduleEvent> events;
	std::set<std::string> ids;
	for (const json &entry : *list) {
		if (!entry.is_object())
			return parse_error("schedule event is not an object");

		const auto get_string = [&entry](const char *key) -> std::optional<std::string> {
			const auto it = entry.find(key);
			if (it == entry.end() || !it->is_string())
				return std::nullopt;
			return it->get<std::string>();
		};

		const auto id = get_string("id");
		const auto name = get_string("name");
		const auto action_text = get_string("action");
		const auto scene = get_string("scene");
		const auto recurrence_text = get_string("recurrence");
		const auto date_text = get_string("date");
		const auto time_text = get_string("time");
		const auto enabled = entry.find("enabled");
		const auto weekdays = entry.find("weekdays");
		if (!id || !name || !action_text || !scene || !recurrence_text || !date_text || !time_text ||
		    enabled == entry.end() || !enabled->is_boolean() || weekdays == entry.end() ||
		    !weekdays->is_array())
			return parse_error("schedule event has missing or invalid fields");

		const auto action = schedule_action_from_string(*action_text);
		const auto recurrence = recurrence_from_string(*recurrence_text);
		const auto date = parse_date(*date_text);
		const auto time = parse_time_of_day(*time_text);
		if (!action || !recurrence || !date || !time)
			return parse_error("schedule event '" + *id + "' has an invalid value");

		ScheduleEvent event;
		event.id = *id;
		event.name = *name;
		event.enabled = enabled->get<bool>();
		event.action = *action;
		event.scene_name = *scene;
		event.recurrence = *recurrence;
		event.date = *date;
		event.time_of_day = *time;
		for (const json &day : *weekdays) {
			if (!day.is_number_unsigned() || day.get<unsigned>() > 6)
				return parse_error("schedule event '" + *id + "' has an invalid weekday");
			event.weekdays |= static_cast<std::uint8_t>(1u << day.get<unsigned>());
		}

		if (auto valid = validate(event); !valid)
			return parse_error("schedule event '" + *id + "': " + valid.error().message);
		if (!ids.insert(event.id).second)
			return parse_error("duplicate schedule event id '" + event.id + "'");
		events.push_back(std::move(event));
	}
	return events;
}

Result<void> save_schedule(const std::filesystem::path &file, const std::vector<ScheduleEvent> &events)
{
	return detail::write_file_atomically(file, serialize_schedule(events));
}

Result<std::vector<ScheduleEvent>> load_schedule(const std::filesystem::path &file)
{
	auto text = detail::read_text_file(file);
	if (!text)
		return text.error();
	return deserialize_schedule(text.value());
}

} // namespace playoutforge::core
