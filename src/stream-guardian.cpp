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

#include "stream-guardian.hpp"

#include "obs-actions.hpp"
#include "ui-helpers.hpp"

#include <obs-module.h>

#include <QMetaObject>
#include <QTimer>

#include <chrono>

namespace playoutforge {

namespace {

constexpr const char *log_component = "guardian";
constexpr std::size_t max_incidents = 200;
constexpr auto max_retry_delay = std::chrono::seconds(120);
constexpr auto stable_after = std::chrono::seconds(60);

core::LogLevel log_level(StreamGuardian::Severity severity)
{
	switch (severity) {
	case StreamGuardian::Severity::error:
		return core::LogLevel::error;
	case StreamGuardian::Severity::warning:
		return core::LogLevel::warning;
	case StreamGuardian::Severity::info:
		break;
	}
	return core::LogLevel::info;
}

} // namespace

StreamGuardian::StreamGuardian(const core::Logger &logger, QObject *parent) : QObject(parent), logger_(logger)
{
	retry_timer_ = new QTimer(this);
	retry_timer_->setSingleShot(true);
	connect(retry_timer_, &QTimer::timeout, this, &StreamGuardian::attempt_restart);
}

StreamGuardian::~StreamGuardian()
{
	shutdown();
}

void StreamGuardian::apply_settings(const core::Settings &settings)
{
	restart_enabled_ = settings.restart_stream_on_failure;
	policy_.set_config({.max_attempts = settings.restart_max_attempts,
			    .initial_delay = std::chrono::seconds(settings.restart_initial_delay_seconds),
			    .max_delay = max_retry_delay,
			    .stable_after = stable_after});
	if (!restart_enabled_ && retry_pending())
		cancel_retry();
}

void StreamGuardian::handle_frontend_event(obs_frontend_event event)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_STREAMING_STARTING:
		attach_output();
		if (status_ != Status::restarting)
			set_status(Status::starting);
		break;

	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		attach_output();
		retry_timer_->stop();
		retry_at_.reset();
		if (status_ == Status::restarting || status_ == Status::waiting_retry)
			add_incident(Severity::info, ui::text("PlayoutForge.Guardian.Incident.Restored"));
		else
			add_incident(Severity::info, ui::text("PlayoutForge.Guardian.Incident.Started"));
		policy_.on_success(core::RetryPolicy::clock::now());
		set_status(Status::live);
		break;

	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		// A restart that never reached "started" (for example the output
		// could not be created) produces no output stop signal.
		if (status_ == Status::restarting)
			on_failure(ui::text("PlayoutForge.Guardian.Incident.RestartFailed"));
		else if (status_ == Status::starting)
			set_status(Status::offline);
		break;

	default:
		break;
	}
}

void StreamGuardian::shutdown() noexcept
{
	if (retry_timer_)
		retry_timer_->stop();
	retry_at_.reset();
	detach_output();
}

void StreamGuardian::attach_output()
{
	obs_output_t *output = obs_frontend_get_streaming_output();
	if (!output)
		return;
	if (output == output_) {
		obs_output_release(output);
		return;
	}

	detach_output();
	output_ = output;
	signal_handler_t *handler = obs_output_get_signal_handler(output_);
	signal_handler_connect(handler, "stop", handle_stop, this);
	signal_handler_connect(handler, "reconnect", handle_reconnect, this);
	signal_handler_connect(handler, "reconnect_success", handle_reconnect_success, this);
}

void StreamGuardian::detach_output() noexcept
{
	if (!output_)
		return;

	// Disconnecting waits for callbacks already running on output threads.
	signal_handler_t *handler = obs_output_get_signal_handler(output_);
	signal_handler_disconnect(handler, "stop", handle_stop, this);
	signal_handler_disconnect(handler, "reconnect", handle_reconnect, this);
	signal_handler_disconnect(handler, "reconnect_success", handle_reconnect_success, this);
	obs_output_release(output_);
	output_ = nullptr;
}

void StreamGuardian::handle_stop(void *data, calldata_t *params)
{
	auto *self = static_cast<StreamGuardian *>(data);
	const int code = static_cast<int>(calldata_int(params, "code"));
	QString last_error;
	if (auto *output = static_cast<obs_output_t *>(calldata_ptr(params, "output"))) {
		if (const char *error = obs_output_get_last_error(output))
			last_error = QString::fromUtf8(error);
	}
	QMetaObject::invokeMethod(
		self, [self, code, last_error] { self->on_output_stopped(code, last_error); }, Qt::QueuedConnection);
}

void StreamGuardian::handle_reconnect(void *data, calldata_t *)
{
	auto *self = static_cast<StreamGuardian *>(data);
	QMetaObject::invokeMethod(
		self,
		[self] {
			if (self->status_ != Status::reconnecting)
				self->add_incident(Severity::warning,
						   ui::text("PlayoutForge.Guardian.Incident.Reconnecting"));
			self->set_status(Status::reconnecting);
		},
		Qt::QueuedConnection);
}

void StreamGuardian::handle_reconnect_success(void *data, calldata_t *)
{
	auto *self = static_cast<StreamGuardian *>(data);
	QMetaObject::invokeMethod(
		self,
		[self] {
			self->add_incident(Severity::info, ui::text("PlayoutForge.Guardian.Incident.Reconnected"));
			self->set_status(Status::live);
		},
		Qt::QueuedConnection);
}

void StreamGuardian::on_output_stopped(int code, const QString &last_error)
{
	if (code == OBS_OUTPUT_SUCCESS) {
		// Stopped on purpose by the user or a schedule.
		if (status_ != Status::offline)
			add_incident(Severity::info, ui::text("PlayoutForge.Guardian.Incident.Stopped"));
		policy_.reset();
		retry_timer_->stop();
		retry_at_.reset();
		set_status(Status::offline);
		return;
	}

	// Already handled (for example via the frontend "stopped" event).
	if (status_ == Status::waiting_retry || status_ == Status::gave_up || status_ == Status::offline)
		return;

	QString reason = ui::from_utf8(obs_actions::describe_output_code(code));
	if (!last_error.isEmpty())
		reason += QString(" (%1)").arg(last_error);
	on_failure(reason);
}

void StreamGuardian::on_failure(const QString &reason)
{
	add_incident(Severity::error, ui::text("PlayoutForge.Guardian.Incident.Failed").arg(reason));

	if (!restart_enabled_) {
		set_status(Status::offline);
		return;
	}

	const auto now = core::RetryPolicy::clock::now();
	const auto delay = policy_.on_failure(now);
	if (!delay) {
		add_incident(Severity::error,
			     ui::text("PlayoutForge.Guardian.Incident.GaveUp").arg(policy_.config().max_attempts));
		set_status(Status::gave_up);
		return;
	}

	retry_at_ = now + *delay;
	retry_timer_->start(std::chrono::duration_cast<std::chrono::milliseconds>(*delay));
	add_incident(Severity::warning, ui::text("PlayoutForge.Guardian.Incident.RetryScheduled")
						.arg(delay->count())
						.arg(policy_.attempts())
						.arg(policy_.config().max_attempts));
	set_status(Status::waiting_retry);
}

void StreamGuardian::attempt_restart()
{
	retry_at_.reset();
	if (obs_actions::streaming_active()) {
		set_status(Status::live);
		return;
	}

	logger_.logf(core::LogLevel::info, log_component, "restarting stream (attempt {} of {})", policy_.attempts(),
		     policy_.config().max_attempts);
	set_status(Status::restarting);
	obs_actions::start_streaming();
}

void StreamGuardian::cancel_retry()
{
	if (!retry_pending() && status_ != Status::gave_up)
		return;
	retry_timer_->stop();
	retry_at_.reset();
	policy_.reset();
	add_incident(Severity::info, ui::text("PlayoutForge.Guardian.Incident.Cancelled"));
	set_status(Status::offline);
}

bool StreamGuardian::retry_pending() const noexcept
{
	return status_ == Status::waiting_retry;
}

void StreamGuardian::add_incident(Severity severity, const QString &message)
{
	logger_.logf(log_level(severity), log_component, "{}", ui::to_utf8(message));
	incidents_.push_front({QDateTime::currentDateTime(), severity, message});
	while (incidents_.size() > max_incidents)
		incidents_.pop_back();
	emit incidents_changed();
}

void StreamGuardian::clear_incidents()
{
	incidents_.clear();
	emit incidents_changed();
}

void StreamGuardian::set_status(Status status)
{
	if (status_ == status)
		return;
	status_ = status;
	emit status_changed();
}

QString StreamGuardian::status_text() const
{
	switch (status_) {
	case Status::offline:
		return ui::text(restart_enabled_ ? "PlayoutForge.Guardian.Status.OfflineArmed"
						 : "PlayoutForge.Guardian.Status.Offline");
	case Status::starting:
		return ui::text("PlayoutForge.Guardian.Status.Starting");
	case Status::live:
		return ui::text(restart_enabled_ ? "PlayoutForge.Guardian.Status.LiveArmed"
						 : "PlayoutForge.Guardian.Status.Live");
	case Status::reconnecting:
		return ui::text("PlayoutForge.Guardian.Status.Reconnecting");
	case Status::waiting_retry: {
		std::int64_t seconds = 0;
		if (retry_at_)
			seconds = std::chrono::ceil<std::chrono::seconds>(*retry_at_ - core::RetryPolicy::clock::now())
					  .count();
		return ui::text("PlayoutForge.Guardian.Status.Waiting")
			.arg(ui::format_countdown(seconds))
			.arg(policy_.attempts())
			.arg(policy_.config().max_attempts);
	}
	case Status::restarting:
		return ui::text("PlayoutForge.Guardian.Status.Restarting");
	case Status::gave_up:
		return ui::text("PlayoutForge.Guardian.Status.GaveUp");
	}
	return {};
}

StreamGuardian::Severity StreamGuardian::status_severity() const noexcept
{
	switch (status_) {
	case Status::live:
		return Severity::info;
	case Status::reconnecting:
	case Status::waiting_retry:
	case Status::restarting:
	case Status::starting:
		return Severity::warning;
	case Status::gave_up:
		return Severity::error;
	case Status::offline:
		break;
	}
	return Severity::info;
}

} // namespace playoutforge
