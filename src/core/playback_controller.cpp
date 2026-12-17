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

#include <playoutforge/core/playback_controller.hpp>

#include <algorithm>
#include <numeric>

namespace playoutforge::core {

std::string_view to_string(PlaybackState state) noexcept
{
	switch (state) {
	case PlaybackState::stopped:
		return "stopped";
	case PlaybackState::playing:
		return "playing";
	case PlaybackState::paused:
		return "paused";
	}
	return "stopped";
}

PlaybackController::PlaybackController(MediaPlayer &player, std::uint32_t shuffle_seed)
	: player_(player),
	  rng_(shuffle_seed)
{
}

void PlaybackController::rebuild_order(std::optional<std::size_t> keep_first)
{
	order_.resize(playlist_.size());
	std::iota(order_.begin(), order_.end(), std::size_t{0});

	if (!playlist_.shuffle() || order_.size() < 2)
		return;

	std::shuffle(order_.begin(), order_.end(), rng_);
	if (keep_first) {
		const auto it = std::find(order_.begin(), order_.end(), *keep_first);
		if (it != order_.end())
			std::iter_swap(order_.begin(), it);
	}
}

std::optional<std::size_t> PlaybackController::order_position_of(std::size_t playlist_index) const noexcept
{
	const auto it = std::find(order_.begin(), order_.end(), playlist_index);
	if (it == order_.end())
		return std::nullopt;
	return static_cast<std::size_t>(it - order_.begin());
}

std::optional<std::size_t> PlaybackController::step(std::size_t position, Direction direction, bool wrap) const noexcept
{
	if (order_.empty())
		return std::nullopt;

	if (direction == Direction::forward) {
		if (position + 1 < order_.size())
			return position + 1;
		return wrap ? std::optional<std::size_t>(0) : std::nullopt;
	}

	if (position > 0)
		return position - 1;
	return wrap ? std::optional<std::size_t>(order_.size() - 1) : std::nullopt;
}

Result<void> PlaybackController::start_from(std::size_t position, Direction direction, bool wrap)
{
	if (order_.empty() || position >= order_.size())
		return make_error(ErrorCode::invalid_argument, "nothing to play");

	Error last_error{ErrorCode::not_found, "no playable item"};
	std::optional<std::size_t> candidate = position;

	for (std::size_t attempt = 0; attempt < order_.size() && candidate; ++attempt) {
		const MediaItem &item = playlist_.items()[order_[*candidate]];
		auto played = player_.play(item);
		if (played) {
			position_ = candidate;
			on_air_ = item;
			current_removed_ = false;
			resume_position_.reset();
			state_ = PlaybackState::playing;
			return {};
		}

		last_error = played.error();
		candidate = step(*candidate, direction, wrap);
	}

	player_.stop();
	state_ = PlaybackState::stopped;
	on_air_.reset();
	return make_error(last_error.code, "no playable item: " + last_error.message);
}

void PlaybackController::set_playlist(Playlist playlist)
{
	const std::optional<std::string> current_id =
		on_air_ ? std::optional<std::string>(on_air_->id)
			: (current_index() ? std::optional<std::string>(playlist_.items()[*current_index()].id)
					   : std::nullopt);

	// Remember what followed the current item, in case it gets removed.
	std::vector<std::string> following_ids;
	if (position_) {
		for (std::size_t p = *position_ + 1; p < order_.size(); ++p)
			following_ids.push_back(playlist_.items()[order_[p]].id);
	}

	playlist_ = std::move(playlist);

	const std::optional<std::size_t> kept = current_id ? playlist_.index_of(*current_id) : std::nullopt;
	rebuild_order(kept);

	if (kept) {
		position_ = order_position_of(*kept);
		if (on_air_)
			on_air_ = playlist_.items()[*kept];
		current_removed_ = false;
		resume_position_.reset();
		return;
	}

	position_.reset();
	if (state_ == PlaybackState::stopped || !current_id) {
		on_air_.reset();
		current_removed_ = false;
		resume_position_.reset();
		return;
	}

	// The item on air was removed: let it finish, then continue with the
	// first surviving item that would have followed it.
	current_removed_ = true;
	resume_position_.reset();
	for (const std::string &id : following_ids) {
		if (const auto index = playlist_.index_of(id)) {
			resume_position_ = order_position_of(*index);
			break;
		}
	}
}

void PlaybackController::set_repeat_mode(RepeatMode mode)
{
	playlist_.set_repeat_mode(mode);
}

void PlaybackController::set_shuffle(bool enabled)
{
	if (playlist_.shuffle() == enabled)
		return;

	const std::optional<std::size_t> current = current_index();
	playlist_.set_shuffle(enabled);
	rebuild_order(current);
	if (current)
		position_ = order_position_of(*current);
}

bool PlaybackController::select(std::string_view item_id)
{
	if (state_ != PlaybackState::stopped)
		return false;
	const auto index = playlist_.index_of(item_id);
	if (!index)
		return false;
	position_ = order_position_of(*index);
	return position_.has_value();
}

Result<void> PlaybackController::play()
{
	if (state_ == PlaybackState::paused) {
		player_.resume();
		state_ = PlaybackState::playing;
		return {};
	}
	if (state_ == PlaybackState::playing)
		return {};
	if (playlist_.empty())
		return make_error(ErrorCode::invalid_argument, "playlist is empty");

	const std::size_t start = position_ ? *position_ : resume_position_.value_or(0);
	return start_from(start, Direction::forward, true);
}

Result<void> PlaybackController::play_at(std::size_t playlist_index)
{
	if (playlist_index >= playlist_.size())
		return make_error(ErrorCode::invalid_argument, "playlist index is out of range");

	const auto position = order_position_of(playlist_index);
	if (!position)
		return make_error(ErrorCode::internal, "play order is out of sync with the playlist");
	return start_from(*position, Direction::forward, true);
}

void PlaybackController::pause()
{
	if (state_ != PlaybackState::playing)
		return;
	player_.pause();
	state_ = PlaybackState::paused;
}

void PlaybackController::stop()
{
	if (state_ == PlaybackState::stopped)
		return;
	player_.stop();
	state_ = PlaybackState::stopped;
	on_air_.reset();
	if (current_removed_) {
		position_ = resume_position_;
		current_removed_ = false;
		resume_position_.reset();
	}
}

Result<void> PlaybackController::next()
{
	if (playlist_.empty()) {
		// The playlist was emptied while an item was on air: nothing follows it.
		if (state_ != PlaybackState::stopped) {
			stop();
			return {};
		}
		return make_error(ErrorCode::invalid_argument, "playlist is empty");
	}

	const bool wrap = playlist_.repeat_mode() == RepeatMode::all;
	std::optional<std::size_t> target;
	if (current_removed_)
		target = resume_position_ ? resume_position_ : (wrap ? std::optional<std::size_t>(0) : std::nullopt);
	else if (position_)
		target = step(*position_, Direction::forward, wrap);
	else
		target = 0;

	if (!target) {
		// Reached the end of the playlist: the next play() starts from the top.
		stop();
		position_.reset();
		return {};
	}
	return start_from(*target, Direction::forward, wrap);
}

Result<void> PlaybackController::previous()
{
	if (playlist_.empty())
		return make_error(ErrorCode::invalid_argument, "playlist is empty");

	const bool wrap = playlist_.repeat_mode() == RepeatMode::all;
	std::size_t target = 0;
	if (current_removed_ && resume_position_)
		target = *step(*resume_position_, Direction::backward, true);
	else if (position_)
		target = step(*position_, Direction::backward, wrap).value_or(0);

	return start_from(target, Direction::backward, wrap);
}

Result<void> PlaybackController::on_media_ended()
{
	if (state_ == PlaybackState::stopped)
		return {};

	if (playlist_.repeat_mode() == RepeatMode::one && position_ && !current_removed_)
		return start_from(*position_, Direction::forward, true);

	if (playlist_.repeat_mode() == RepeatMode::all && playlist_.shuffle() && position_ &&
	    *position_ + 1 >= order_.size() && !current_removed_) {
		// A full shuffled pass is complete: reshuffle, avoiding an immediate repeat
		// of the item that just finished where possible.
		const std::size_t finished = order_[*position_];
		rebuild_order(std::nullopt);
		if (order_.size() > 1 && order_.front() == finished)
			std::iter_swap(order_.begin(), order_.end() - 1);
		return start_from(0, Direction::forward, true);
	}

	return next();
}

std::optional<std::size_t> PlaybackController::current_index() const noexcept
{
	if (!position_ || *position_ >= order_.size())
		return std::nullopt;
	return order_[*position_];
}

const MediaItem *PlaybackController::current_item() const noexcept
{
	return on_air_ ? &*on_air_ : nullptr;
}

std::optional<std::size_t> PlaybackController::upcoming_index() const noexcept
{
	if (order_.empty())
		return std::nullopt;

	// When stopped, "upcoming" is what play() would start with.
	if (state_ == PlaybackState::stopped)
		return position_ ? order_[*position_] : order_.front();

	const bool wrap = playlist_.repeat_mode() == RepeatMode::all;
	if (current_removed_) {
		if (resume_position_)
			return order_[*resume_position_];
		return wrap ? std::optional<std::size_t>(order_.front()) : std::nullopt;
	}
	if (!position_)
		return std::nullopt;
	if (playlist_.repeat_mode() == RepeatMode::one)
		return order_[*position_];

	const auto next_position = step(*position_, Direction::forward, wrap);
	if (!next_position)
		return std::nullopt;
	return order_[*next_position];
}

} // namespace playoutforge::core
