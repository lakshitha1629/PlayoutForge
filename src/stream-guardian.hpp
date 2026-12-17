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

#include <playoutforge/core/logger.hpp>
#include <playoutforge/core/retry_policy.hpp>
#include <playoutforge/core/settings.hpp>

#include <obs-frontend-api.h>

#include <QDateTime>
#include <QObject>
#include <QString>

#include <deque>
#include <optional>

class QTimer;

namespace playoutforge {

// Watches the OBS streaming output. When the stream stops unexpectedly
// (after OBS's own reconnect attempts have given up) it restarts streaming
// with bounded exponential backoff, and keeps a history of incidents.
//
// A stop requested by the user (or a schedule) is never treated as a failure.
// All methods must be called from the OBS UI thread.
class StreamGuardian final : public QObject {
	Q_OBJECT

public:
	enum class Severity { info, warning, error };
	struct Incident {
		QDateTime time;
		Severity severity;
		QString message;
	};

	explicit StreamGuardian(const core::Logger &logger, QObject *parent = nullptr);
	~StreamGuardian() override;

	void apply_settings(const core::Settings &settings);
	// Forwarded OBS frontend events (streaming started/stopped and so on).
	void handle_frontend_event(obs_frontend_event event);
	// Releases the streaming output. Call before OBS clears its scene data.
	void shutdown() noexcept;

	// Gives up a pending automatic restart.
	void cancel_retry();
	[[nodiscard]] bool retry_pending() const noexcept;

	void add_incident(Severity severity, const QString &message);
	[[nodiscard]] const std::deque<Incident> &incidents() const noexcept { return incidents_; }
	void clear_incidents();

	// One-line summary of the stream state for the UI.
	[[nodiscard]] QString status_text() const;
	[[nodiscard]] Severity status_severity() const noexcept;

signals:
	void incidents_changed();
	void status_changed();

private:
	enum class Status { offline, starting, live, reconnecting, waiting_retry, restarting, gave_up };

	void attach_output();
	void detach_output() noexcept;
	void on_output_stopped(int code, const QString &last_error);
	void on_failure(const QString &reason);
	void attempt_restart();
	void set_status(Status status);

	static void handle_stop(void *data, calldata_t *params);
	static void handle_reconnect(void *data, calldata_t *params);
	static void handle_reconnect_success(void *data, calldata_t *params);

	const core::Logger &logger_;
	core::RetryPolicy policy_;
	bool restart_enabled_ = false;
	Status status_ = Status::offline;
	obs_output_t *output_ = nullptr; // strong reference
	QTimer *retry_timer_ = nullptr;
	std::optional<core::RetryPolicy::clock::time_point> retry_at_;
	std::deque<Incident> incidents_;
};

} // namespace playoutforge
