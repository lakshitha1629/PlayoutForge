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

#include <gtest/gtest.h>

namespace playoutforge::core {
namespace {

using namespace std::chrono;

sys_seconds utc(int y, unsigned m, unsigned d, int h, int min = 0, int s = 0)
{
	return sys_days{year{y} / month{m} / day{d}} + hours{h} + minutes{min} + seconds{s};
}

ScheduleEvent event(const std::string &id, Recurrence recurrence, year_month_day date, seconds time_of_day)
{
	ScheduleEvent e;
	e.id = id;
	e.name = id;
	e.recurrence = recurrence;
	e.date = date;
	e.time_of_day = time_of_day;
	return e;
}

constexpr year_month_day dec_4{year{2026}, December, day{4}};

class SchedulerUtcTest : public ::testing::Test {
protected:
	Scheduler scheduler{locate_zone("UTC"), minutes(5)};
};

TEST_F(SchedulerUtcTest, EmptyScheduleFiresNothing)
{
	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 4, 10)).empty());
	EXPECT_FALSE(scheduler.next_due(utc(2026, 12, 4, 10)).has_value());
}

TEST_F(SchedulerUtcTest, OneTimeEventFiresOnceAtItsTime)
{
	scheduler.set_events({event("news", Recurrence::once, dec_4, hours(18))});

	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 4, 17, 59, 59)).empty());
	auto fired = scheduler.poll(utc(2026, 12, 4, 18, 0, 0));
	ASSERT_EQ(fired.size(), 1u);
	EXPECT_EQ(fired[0].event.id, "news");
	EXPECT_EQ(fired[0].scheduled_time, utc(2026, 12, 4, 18));

	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 4, 18, 0, 1)).empty());
	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 5, 18, 0, 0)).empty());
}

TEST_F(SchedulerUtcTest, EventFiresWhenPollSkipsPastItsExactSecond)
{
	scheduler.set_events({event("news", Recurrence::once, dec_4, hours(18))});

	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 4, 17, 59, 58)).empty());
	EXPECT_EQ(scheduler.poll(utc(2026, 12, 4, 18, 0, 2)).size(), 1u);
}

TEST_F(SchedulerUtcTest, DailyEventFiresEveryDayFromStartDate)
{
	scheduler.set_events({event("morning", Recurrence::daily, dec_4, hours(6))});

	EXPECT_EQ(scheduler.poll(utc(2026, 12, 4, 6)).size(), 1u);
	EXPECT_EQ(scheduler.poll(utc(2026, 12, 5, 6)).size(), 1u);
	EXPECT_EQ(scheduler.poll(utc(2026, 12, 6, 6)).size(), 1u);
}

TEST_F(SchedulerUtcTest, DailyEventDoesNotFireBeforeStartDate)
{
	scheduler.set_events({event("morning", Recurrence::daily, dec_4, hours(6))});
	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 3, 6)).empty());
}

TEST_F(SchedulerUtcTest, WeeklyEventFiresOnlyOnSelectedWeekdays)
{
	// 2026-12-04 is a Friday.
	ScheduleEvent weekly = event("show", Recurrence::weekly, dec_4, hours(20));
	weekly.weekdays = weekday_bit(Monday) | weekday_bit(Friday);
	scheduler.set_events({weekly});

	EXPECT_EQ(scheduler.poll(utc(2026, 12, 4, 20)).size(), 1u); // Friday
	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 5, 20)).empty());  // Saturday
	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 6, 20)).empty());  // Sunday
	EXPECT_EQ(scheduler.poll(utc(2026, 12, 7, 20)).size(), 1u); // Monday
}

TEST_F(SchedulerUtcTest, DisabledEventsNeverFire)
{
	ScheduleEvent disabled = event("off", Recurrence::daily, dec_4, hours(9));
	disabled.enabled = false;
	scheduler.set_events({disabled});

	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 4, 9)).empty());
	EXPECT_FALSE(scheduler.next_due(utc(2026, 12, 4, 0)).has_value());
}

TEST_F(SchedulerUtcTest, MissedEventOlderThanGraceIsSkipped)
{
	scheduler.set_events({event("early", Recurrence::once, dec_4, hours(9))});

	// First poll happens an hour late (OBS was closed at 09:00).
	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 4, 10)).empty());
}

TEST_F(SchedulerUtcTest, RecentlyMissedEventWithinGraceStillFires)
{
	scheduler.set_events({event("early", Recurrence::once, dec_4, hours(9) + minutes(57))});

	EXPECT_EQ(scheduler.poll(utc(2026, 12, 4, 10)).size(), 1u);
}

TEST_F(SchedulerUtcTest, ForwardClockJumpSkipsOldOccurrences)
{
	scheduler.set_events({event("hourly-ish", Recurrence::daily, dec_4, hours(12))});

	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 4, 11)).empty());
	// Clock jumps forward three days: only occurrences within grace may fire.
	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 7, 13)).empty());
}

TEST_F(SchedulerUtcTest, BackwardClockMoveDoesNotRefire)
{
	scheduler.set_events({event("news", Recurrence::daily, dec_4, hours(18))});

	ASSERT_EQ(scheduler.poll(utc(2026, 12, 4, 18)).size(), 1u);
	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 4, 17, 58)).empty());
	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 4, 18, 1)).empty());
}

TEST_F(SchedulerUtcTest, RestartWithinGraceDoesNotRefireWhenHandledTimeIsRestored)
{
	const auto events = std::vector<ScheduleEvent>{event("news", Recurrence::once, dec_4, hours(18))};
	scheduler.set_events(events);
	ASSERT_EQ(scheduler.poll(utc(2026, 12, 4, 18)).size(), 1u);
	ASSERT_EQ(scheduler.handled_until(), utc(2026, 12, 4, 18));

	// OBS restarts 45 seconds later with a fresh scheduler.
	Scheduler restarted(locate_zone("UTC"), minutes(5));
	restarted.set_events(events);
	restarted.set_handled_until(*scheduler.handled_until());
	EXPECT_TRUE(restarted.poll(utc(2026, 12, 4, 18, 0, 45)).empty());

	// Without the restored time the occurrence would run again.
	Scheduler forgetful(locate_zone("UTC"), minutes(5));
	forgetful.set_events(events);
	EXPECT_EQ(forgetful.poll(utc(2026, 12, 4, 18, 0, 45)).size(), 1u);
}

TEST_F(SchedulerUtcTest, HandledTimeDoesNotBlockLaterOccurrences)
{
	scheduler.set_events({event("daily", Recurrence::daily, dec_4, hours(6))});
	scheduler.set_handled_until(utc(2026, 12, 4, 6));
	EXPECT_TRUE(scheduler.poll(utc(2026, 12, 4, 6, 1)).empty());
	EXPECT_EQ(scheduler.poll(utc(2026, 12, 5, 6)).size(), 1u);
}

TEST_F(SchedulerUtcTest, SimultaneousEventsFireTogetherInOrder)
{
	scheduler.set_events({event("b", Recurrence::once, dec_4, hours(18)),
			      event("a", Recurrence::once, dec_4, hours(17) + minutes(59))});

	auto fired = scheduler.poll(utc(2026, 12, 4, 18));
	ASSERT_EQ(fired.size(), 2u);
	EXPECT_EQ(fired[0].event.id, "a");
	EXPECT_EQ(fired[1].event.id, "b");
}

TEST_F(SchedulerUtcTest, NextOccurrenceAndNextDue)
{
	ScheduleEvent daily = event("daily", Recurrence::daily, dec_4, hours(6));
	ScheduleEvent once = event("once", Recurrence::once, dec_4, hours(12));
	scheduler.set_events({daily, once});

	EXPECT_EQ(scheduler.next_occurrence(daily, utc(2026, 12, 4, 7)), utc(2026, 12, 5, 6));
	EXPECT_EQ(scheduler.next_occurrence(once, utc(2026, 12, 4, 7)), utc(2026, 12, 4, 12));
	EXPECT_FALSE(scheduler.next_occurrence(once, utc(2026, 12, 4, 12)).has_value());

	auto next = scheduler.next_due(utc(2026, 12, 4, 7));
	ASSERT_TRUE(next.has_value());
	EXPECT_EQ(next->event.id, "once");
}

TEST_F(SchedulerUtcTest, NextOccurrenceOfWeeklyEventFindsNextWeekday)
{
	ScheduleEvent weekly = event("w", Recurrence::weekly, dec_4, hours(8));
	weekly.weekdays = weekday_bit(Wednesday);

	// Friday 2026-12-04 -> next Wednesday is 2026-12-09.
	EXPECT_EQ(scheduler.next_occurrence(weekly, utc(2026, 12, 4, 0)), utc(2026, 12, 9, 8));
}

TEST(SchedulerDstTest, KeepsLocalWallClockTimeAcrossDaylightSavingChange)
{
	Scheduler scheduler(locate_zone("America/New_York"));
	const ScheduleEvent daily =
		event("evening", Recurrence::daily, year_month_day{year{2026}, March, day{1}}, hours(18));

	// 18:00 EST = 23:00 UTC before the change; 18:00 EDT = 22:00 UTC after it.
	EXPECT_EQ(scheduler.next_occurrence(daily, utc(2026, 3, 7, 12)), utc(2026, 3, 7, 23));
	EXPECT_EQ(scheduler.next_occurrence(daily, utc(2026, 3, 9, 12)), utc(2026, 3, 9, 22));
}

TEST(SchedulerDstTest, TimeSkippedBySpringForwardRunsAtTheTransition)
{
	Scheduler scheduler(locate_zone("America/New_York"));
	// 02:30 does not exist on 2026-03-08 in New York (02:00 EST -> 03:00 EDT).
	scheduler.set_events(
		{event("gap", Recurrence::once, year_month_day{year{2026}, March, day{8}}, hours(2) + minutes(30))});

	auto fired = scheduler.poll(utc(2026, 3, 8, 7, 1));
	ASSERT_EQ(fired.size(), 1u);
	EXPECT_EQ(fired[0].scheduled_time, utc(2026, 3, 8, 7));
}

TEST(SchedulerDstTest, TimeRepeatedByFallBackRunsOnce)
{
	Scheduler scheduler(locate_zone("America/New_York"));
	// 01:30 happens twice on 2026-11-01 in New York (EDT, then EST).
	scheduler.set_events({event("overlap", Recurrence::daily, year_month_day{year{2026}, November, day{1}},
				    hours(1) + minutes(30))});

	int fired = 0;
	for (sys_seconds t = utc(2026, 11, 1, 5); t <= utc(2026, 11, 1, 7); t += minutes(1))
		fired += static_cast<int>(scheduler.poll(t).size());
	EXPECT_EQ(fired, 1);
}

TEST(ScheduleValidationTest, RejectsInvalidEvents)
{
	ScheduleEvent valid = event("ok", Recurrence::once, dec_4, hours(1));
	EXPECT_TRUE(validate(valid));

	ScheduleEvent no_id = valid;
	no_id.id.clear();
	EXPECT_FALSE(validate(no_id));

	ScheduleEvent bad_time = valid;
	bad_time.time_of_day = hours(24);
	EXPECT_FALSE(validate(bad_time));

	ScheduleEvent weekly_without_days = valid;
	weekly_without_days.recurrence = Recurrence::weekly;
	EXPECT_FALSE(validate(weekly_without_days));

	ScheduleEvent scene_without_name = valid;
	scene_without_name.action = ScheduleAction::switch_scene;
	EXPECT_FALSE(validate(scene_without_name));

	ScheduleEvent bad_date = valid;
	bad_date.date = year_month_day{year{2026}, February, day{30}};
	EXPECT_FALSE(validate(bad_date));
}

TEST(ScheduleStorageTest, RoundTripsAllFields)
{
	ScheduleEvent a = event("a", Recurrence::weekly, dec_4, hours(20) + minutes(15) + seconds(30));
	a.name = "Evening \"Show\"";
	a.weekdays = weekday_bit(Sunday) | weekday_bit(Saturday);
	a.action = ScheduleAction::switch_scene;
	a.scene_name = "Live Studio";
	ScheduleEvent b = event("b", Recurrence::once, dec_4, seconds(0));
	b.enabled = false;
	b.action = ScheduleAction::stop_streaming;

	auto restored = deserialize_schedule(serialize_schedule({a, b}));

	ASSERT_TRUE(restored) << restored.error().message;
	EXPECT_EQ(restored.value(), (std::vector<ScheduleEvent>{a, b}));
}

TEST(ScheduleStorageTest, RejectsMalformedDocuments)
{
	const std::string valid_event =
		R"({"id":"a","name":"n","enabled":true,"action":"start_playlist","scene":"","recurrence":"once","date":"2026-12-04","time":"18:00:00","weekdays":[]})";
	const char *invalid[] = {
		"",
		"{}",
		R"({"version":2,"events":[]})",
		R"({"version":1,"events":{}})",
		R"({"version":1,"events":[{"id":"a"}]})",
		R"({"version":1,"events":[{"id":"a","name":"n","enabled":true,"action":"explode","scene":"","recurrence":"once","date":"2026-12-04","time":"18:00:00","weekdays":[]}]})",
		R"({"version":1,"events":[{"id":"a","name":"n","enabled":true,"action":"start_playlist","scene":"","recurrence":"once","date":"2026-13-04","time":"18:00:00","weekdays":[]}]})",
		R"({"version":1,"events":[{"id":"a","name":"n","enabled":true,"action":"start_playlist","scene":"","recurrence":"once","date":"2026-12-04","time":"25:00:00","weekdays":[]}]})",
		R"({"version":1,"events":[{"id":"a","name":"n","enabled":true,"action":"start_playlist","scene":"","recurrence":"weekly","date":"2026-12-04","time":"18:00:00","weekdays":[9]}]})",
	};
	for (const char *document : invalid)
		EXPECT_FALSE(deserialize_schedule(document)) << document;

	const std::string duplicate = R"({"version":1,"events":[)" + valid_event + "," + valid_event + "]}";
	EXPECT_FALSE(deserialize_schedule(duplicate));
	EXPECT_TRUE(deserialize_schedule(R"({"version":1,"events":[)" + valid_event + "]}"));
}

} // namespace
} // namespace playoutforge::core
