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

#include "obs-media-player.hpp"

#include "player-source.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <filesystem>
#include <string_view>
#include <system_error>
#include <utility>

namespace playoutforge {

namespace {

constexpr const char *player_source_name = "PlayoutForge Player";
constexpr const char *ffmpeg_source_id = "ffmpeg_source";
constexpr const char *log_component = "player";

bool file_exists(const std::string &utf8_path)
{
	std::error_code ec;
	const std::filesystem::path path(std::u8string(utf8_path.begin(), utf8_path.end()));
	return std::filesystem::is_regular_file(path, ec);
}

bool is_url(std::string_view path)
{
	return path.find("://") != std::string_view::npos;
}

// Adds the player source to the current scene if it is not there yet,
// scaled to fit the output canvas.
void ensure_in_current_scene(obs_source_t *source)
{
	obs_source_t *scene_source = obs_frontend_get_current_scene();
	if (!scene_source)
		return;

	obs_scene_t *scene = obs_scene_from_source(scene_source);
	if (scene && !obs_scene_find_source(scene, obs_source_get_name(source))) {
		obs_sceneitem_t *item = obs_scene_add(scene, source);
		if (item) {
			obs_video_info video = {};
			if (obs_get_video_info(&video)) {
				vec2 bounds;
				vec2_set(&bounds, static_cast<float>(video.base_width),
					 static_cast<float>(video.base_height));
				obs_sceneitem_set_bounds_type(item, OBS_BOUNDS_SCALE_INNER);
				obs_sceneitem_set_bounds_alignment(item, OBS_ALIGN_CENTER);
				obs_sceneitem_set_bounds(item, &bounds);
			}
		}
	}

	obs_source_release(scene_source);
}

} // namespace

ObsMediaPlayer::ObsMediaPlayer(const core::Logger &logger, QObject *parent) : QObject(parent), logger_(logger) {}

ObsMediaPlayer::~ObsMediaPlayer()
{
	release();
}

void ObsMediaPlayer::retire(MediaClip *&clip) noexcept
{
	if (!clip)
		return;
	clip->disconnect();
	clip->shutdown();
	// This can run inside one of the clip's own signals.
	clip->deleteLater();
	clip = nullptr;
}

void ObsMediaPlayer::release_clips() noexcept
{
	if (source_)
		player_source::set_child(source_, nullptr);
	retire(outgoing_);
	retire(current_);
	retire(next_);
}

void ObsMediaPlayer::release() noexcept
{
	release_clips();
	if (source_) {
		obs_source_release(source_);
		source_ = nullptr;
	}
}

core::Result<obs_source_t *> ObsMediaPlayer::ensure_source()
{
	// The source can disappear when the user deletes it or switches scene collection.
	if (source_ && !obs_source_removed(source_))
		return source_;
	release();

	obs_source_t *source = obs_get_source_by_name(player_source_name);
	if (source && !player_source::is_player(source)) {
		obs_source_t *old_source = source;
		const bool replaceable = std::string_view(obs_source_get_id(old_source)) == ffmpeg_source_id;
		source = replaceable ? player_source::replace_media_source(old_source) : nullptr;
		obs_source_release(old_source);
		if (!replaceable)
			return core::make_error(core::ErrorCode::invalid_argument,
						std::string("a source named '") + player_source_name +
							"' exists but is not a PlayoutForge player");
		if (source)
			logger_.log(core::LogLevel::info, log_component,
				    "replaced the player Media Source of an earlier version in all scenes");
	} else if (!source) {
		source = obs_source_create(player_source::source_id, player_source_name, nullptr, nullptr);
		if (source)
			logger_.log(core::LogLevel::info, log_component, "created player source");
	}
	if (!source)
		return core::make_error(core::ErrorCode::internal, "failed to create the player source");

	source_ = source;
	return source_;
}

core::Result<void> ObsMediaPlayer::play(const core::MediaItem &item)
{
	if (!is_url(item.path) && !file_exists(item.path)) {
		logger_.logf(core::LogLevel::warning, log_component, "skipping missing file '{}'", item.path);
		return core::make_error(core::ErrorCode::not_found, "file not found: " + item.path);
	}

	auto source = ensure_source();
	if (!source) {
		logger_.logf(core::LogLevel::error, log_component, "{}", source.error().message);
		return source.error();
	}
	ensure_in_current_scene(source.value());

	std::optional<std::int64_t> resume_ms;
	if (resume_point_ && resume_point_->item_id == item.id)
		resume_ms = resume_point_->position_ms;
	resume_point_.reset();

	MediaClip *clip = nullptr;
	if (next_ && !resume_ms && !next_->unusable() && core::plays_same_media(next_->item(), item))
		clip = std::exchange(next_, nullptr);
	else
		retire(next_);
	const bool prepared = clip != nullptr;
	if (!clip) {
		clip = new MediaClip(item, resume_ms, logger_, this);
		if (!clip->open()) {
			retire(clip);
			return core::make_error(core::ErrorCode::internal, "failed to create a media source");
		}
	}

	// Keep the picture that is on air until the new item is ready. An item that
	// never got on air has none.
	if (current_ && current_->on_air()) {
		current_->disconnect();
		current_->freeze();
		retire(outgoing_);
		outgoing_ = std::exchange(current_, nullptr);
	} else {
		retire(current_);
	}

	current_ = clip;
	connect(clip, &MediaClip::went_on_air, this, [this, clip] { on_clip_on_air(clip); });
	connect(clip, &MediaClip::finished, this, &ObsMediaPlayer::finished);
	connect(clip, &MediaClip::failed, this, &ObsMediaPlayer::failed);
	logger_.logf(core::LogLevel::info, log_component, "playing '{}'{}", item.title, prepared ? " (prepared)" : "");
	clip->take(source_);
	return {};
}

void ObsMediaPlayer::on_clip_on_air(const MediaClip *clip)
{
	if (clip != current_)
		return;
	player_source::set_child(source_, clip->source());
	retire(outgoing_);
}

void ObsMediaPlayer::prepare(const core::MediaItem *item)
{
	if (!current_ || !current_->on_air())
		return;
	// Streams are opened when they are due: a live stream cannot wait.
	if (!item || is_url(item->path)) {
		retire(next_);
		return;
	}
	if (next_ && core::plays_same_media(next_->item(), *item))
		return;
	retire(next_);
	if (!file_exists(item->path))
		return;
	next_ = new MediaClip(*item, std::nullopt, logger_, this);
	if (!next_->open())
		retire(next_);
}

void ObsMediaPlayer::pause()
{
	if (current_)
		current_->pause();
}

void ObsMediaPlayer::resume()
{
	if (current_)
		current_->resume();
}

void ObsMediaPlayer::stop()
{
	release_clips();
}

void ObsMediaPlayer::resume_at(std::string item_id, std::int64_t position_ms)
{
	resume_point_ = ResumePoint{std::move(item_id), position_ms};
}

std::optional<MediaClip::Progress> ObsMediaPlayer::progress() const
{
	return current_ ? current_->progress() : std::nullopt;
}

} // namespace playoutforge
