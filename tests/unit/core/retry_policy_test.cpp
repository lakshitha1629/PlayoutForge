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

#include <gtest/gtest.h>

namespace playoutforge::core {
namespace {

using namespace std::chrono;
using clock = RetryPolicy::clock;

const clock::time_point t0{};

TEST(RetryPolicyTest, BacksOffExponentiallyUpToMaximum)
{
	RetryPolicy policy({.max_attempts = 10, .initial_delay = 5s, .max_delay = 30s, .stable_after = 60s});

	EXPECT_EQ(policy.on_failure(t0), 5s);
	EXPECT_EQ(policy.on_failure(t0), 10s);
	EXPECT_EQ(policy.on_failure(t0), 20s);
	EXPECT_EQ(policy.on_failure(t0), 30s);
	EXPECT_EQ(policy.on_failure(t0), 30s);
}

TEST(RetryPolicyTest, GivesUpAfterMaxAttempts)
{
	RetryPolicy policy({.max_attempts = 2, .initial_delay = 1s, .max_delay = 10s, .stable_after = 60s});

	EXPECT_TRUE(policy.on_failure(t0).has_value());
	EXPECT_TRUE(policy.on_failure(t0).has_value());
	EXPECT_FALSE(policy.on_failure(t0).has_value());
	EXPECT_TRUE(policy.exhausted());
}

TEST(RetryPolicyTest, ShortLivedRecoveryDoesNotResetAttempts)
{
	RetryPolicy policy({.max_attempts = 2, .initial_delay = 1s, .max_delay = 10s, .stable_after = 60s});

	ASSERT_TRUE(policy.on_failure(t0));
	policy.on_success(t0 + 5s);
	ASSERT_TRUE(policy.on_failure(t0 + 10s));
	policy.on_success(t0 + 15s);
	EXPECT_FALSE(policy.on_failure(t0 + 20s).has_value());
}

TEST(RetryPolicyTest, StableRunResetsAttempts)
{
	RetryPolicy policy({.max_attempts = 2, .initial_delay = 1s, .max_delay = 10s, .stable_after = 60s});

	ASSERT_TRUE(policy.on_failure(t0));
	ASSERT_TRUE(policy.on_failure(t0));
	policy.on_success(t0 + 10s);

	EXPECT_EQ(policy.on_failure(t0 + 120s), 1s);
	EXPECT_EQ(policy.attempts(), 1);
}

TEST(RetryPolicyTest, ResetClearsState)
{
	RetryPolicy policy({.max_attempts = 1, .initial_delay = 1s, .max_delay = 10s, .stable_after = 60s});
	ASSERT_TRUE(policy.on_failure(t0));
	ASSERT_FALSE(policy.on_failure(t0));

	policy.reset();
	EXPECT_EQ(policy.attempts(), 0);
	EXPECT_TRUE(policy.on_failure(t0).has_value());
}

TEST(RetryPolicyTest, LargeAttemptCountsDoNotOverflow)
{
	RetryPolicy policy({.max_attempts = 100, .initial_delay = 1s, .max_delay = 600s, .stable_after = 60s});
	for (int i = 0; i < 99; ++i) {
		auto delay = policy.on_failure(t0);
		ASSERT_TRUE(delay.has_value());
		EXPECT_GE(*delay, 1s);
		EXPECT_LE(*delay, 600s);
	}
}

} // namespace
} // namespace playoutforge::core
