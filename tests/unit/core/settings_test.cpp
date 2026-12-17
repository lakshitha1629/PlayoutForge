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

#include <playoutforge/core/settings.hpp>

#include <gtest/gtest.h>

namespace playoutforge::core {
namespace {

TEST(SettingsTest, RoundTripsAllFields)
{
	Settings settings;
	settings.resume_on_startup = true;
	settings.restart_stream_on_failure = true;
	settings.restart_max_attempts = 7;
	settings.restart_initial_delay_seconds = 12;
	settings.fallback_scene = "Technical Difficulties";

	auto restored = deserialize_settings(serialize_settings(settings));

	ASSERT_TRUE(restored);
	EXPECT_EQ(restored.value(), settings);
}

TEST(SettingsTest, MissingFieldsUseDefaults)
{
	auto restored = deserialize_settings(R"({"version":1})");
	ASSERT_TRUE(restored);
	EXPECT_EQ(restored.value(), Settings{});
}

TEST(SettingsTest, WrongTypesUseDefaults)
{
	auto restored = deserialize_settings(R"({"resume_on_startup":"yes","restart_max_attempts":"many"})");
	ASSERT_TRUE(restored);
	EXPECT_EQ(restored.value(), Settings{});
}

TEST(SettingsTest, OutOfRangeValuesAreClamped)
{
	auto restored = deserialize_settings(R"({"restart_max_attempts":100000,"restart_initial_delay_seconds":-4})");
	ASSERT_TRUE(restored);
	EXPECT_EQ(restored.value().restart_max_attempts, 50);
	EXPECT_EQ(restored.value().restart_initial_delay_seconds, 1);
}

TEST(SettingsTest, RejectsNonObjectDocuments)
{
	EXPECT_FALSE(deserialize_settings("not json"));
	EXPECT_FALSE(deserialize_settings("[1,2]"));
}

TEST(PlayoutStateTest, RoundTrips)
{
	const PlayoutState state{"item42", 83500, true, 1796400000};
	auto restored = deserialize_playout_state(serialize_playout_state(state));
	ASSERT_TRUE(restored);
	EXPECT_EQ(restored.value(), state);
}

TEST(PlayoutStateTest, NegativePositionIsClampedToZero)
{
	auto restored = deserialize_playout_state(R"({"item_id":"a","position_ms":-50,"playing":true})");
	ASSERT_TRUE(restored);
	EXPECT_EQ(restored.value().position_ms, 0);
}

} // namespace
} // namespace playoutforge::core
