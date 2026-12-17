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

#include "player-source.hpp"

#include <obs-module.h>

#include <atomic>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace playoutforge::player_source {

namespace {

// Lock order: clips deliver their audio to the player while OBS holds locks of
// the clip. OBS asks for the size of the player while it holds locks of the player,
// so answering must not call into the clip, or the two can wait for each other
// forever. The size is therefore kept here and updated where OBS holds neither.
struct Player {
	std::mutex mutex;
	obs_source_t *child = nullptr; // strong reference
	std::atomic<uint32_t> width{0};
	std::atomic<uint32_t> height{0};

	Player() = default;
	Player(const Player &) = delete;
	Player &operator=(const Player &) = delete;
	~Player() { obs_source_release(child); }

	// Returns a new reference, so that the lock is not held while rendering.
	obs_source_t *acquire()
	{
		const std::lock_guard lock(mutex);
		return child ? obs_source_get_ref(child) : nullptr;
	}

	void update_size(obs_source_t *source)
	{
		width = source ? obs_source_get_width(source) : 0;
		height = source ? obs_source_get_height(source) : 0;
	}
};

void *create(obs_data_t *, obs_source_t *)
{
	return new Player();
}

void destroy(void *data)
{
	delete static_cast<Player *>(data);
}

uint32_t width(void *data)
{
	return static_cast<Player *>(data)->width;
}

uint32_t height(void *data)
{
	return static_cast<Player *>(data)->height;
}

void tick(void *data, float)
{
	auto *player = static_cast<Player *>(data);
	obs_source_t *child = player->acquire();
	player->update_size(child);
	obs_source_release(child);
}

void render(void *data, gs_effect_t *)
{
	if (obs_source_t *child = static_cast<Player *>(data)->acquire()) {
		obs_source_video_render(child);
		obs_source_release(child);
	}
}

gs_color_space color_space(void *data, size_t count, const gs_color_space *preferred)
{
	obs_source_t *child = static_cast<Player *>(data)->acquire();
	const gs_color_space space = child ? obs_source_get_color_space(child, count, preferred) : GS_CS_SRGB;
	obs_source_release(child);
	return space;
}

obs_properties_t *properties(void *)
{
	obs_properties_t *props = obs_properties_create();
	obs_properties_add_text(props, "info", obs_module_text("PlayoutForge.Player.Info"), OBS_TEXT_INFO);
	return props;
}

struct FindItems {
	obs_source_t *source;
	std::vector<obs_sceneitem_t *> found; // strong references
};

bool find_item(obs_scene_t *, obs_sceneitem_t *item, void *param)
{
	auto *search = static_cast<FindItems *>(param);
	if (obs_sceneitem_is_group(item))
		obs_sceneitem_group_enum_items(item, find_item, param);
	if (obs_sceneitem_get_source(item) == search->source) {
		obs_sceneitem_addref(item);
		search->found.push_back(item);
	}
	return true;
}

bool find_in_scene(void *param, obs_source_t *scene_source)
{
	if (obs_scene_t *scene = obs_scene_from_source(scene_source))
		obs_scene_enum_items(scene, find_item, param);
	return true;
}

void replace_item(obs_sceneitem_t *old_item, obs_source_t *replacement)
{
	obs_sceneitem_t *item = obs_scene_add(obs_sceneitem_get_scene(old_item), replacement);
	if (!item)
		return;

	obs_transform_info transform = {};
	obs_sceneitem_get_info2(old_item, &transform);
	obs_sceneitem_set_info2(item, &transform);
	obs_sceneitem_crop crop = {};
	obs_sceneitem_get_crop(old_item, &crop);
	obs_sceneitem_set_crop(item, &crop);
	obs_sceneitem_set_scale_filter(item, obs_sceneitem_get_scale_filter(old_item));
	obs_sceneitem_set_blending_method(item, obs_sceneitem_get_blending_method(old_item));
	obs_sceneitem_set_blending_mode(item, obs_sceneitem_get_blending_mode(old_item));
	obs_sceneitem_set_visible(item, obs_sceneitem_visible(old_item));
	obs_sceneitem_set_order_position(item, obs_sceneitem_get_order_position(old_item));
	obs_sceneitem_set_locked(item, obs_sceneitem_locked(old_item));
	obs_sceneitem_remove(old_item);
}

} // namespace

void register_type()
{
	obs_source_info info = {};
	info.id = source_id;
	info.type = OBS_SOURCE_TYPE_INPUT;
	// Not offered in the "add source" menu: the plugin creates it when needed.
	info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_AUDIO | OBS_SOURCE_CUSTOM_DRAW | OBS_SOURCE_SRGB |
			    OBS_SOURCE_DO_NOT_DUPLICATE | OBS_SOURCE_CAP_DISABLED;
	info.get_name = [](void *) {
		return obs_module_text("PlayoutForge.Player.Type");
	};
	info.create = create;
	info.destroy = destroy;
	info.get_width = width;
	info.get_height = height;
	info.video_tick = tick;
	info.video_render = render;
	info.video_get_color_space = color_space;
	info.get_properties = properties;
	info.icon_type = OBS_ICON_TYPE_MEDIA;
	obs_register_source(&info);
}

bool is_player(obs_source_t *source)
{
	const char *id = source ? obs_source_get_id(source) : nullptr;
	return id && std::string_view(id) == source_id;
}

void set_child(obs_source_t *player, obs_source_t *child)
{
	auto *data = is_player(player) ? static_cast<Player *>(obs_obj_get_data(player)) : nullptr;
	if (!data)
		return;
	obs_source_t *other = child ? obs_source_get_ref(child) : nullptr;
	data->update_size(child);
	{
		const std::lock_guard lock(data->mutex);
		std::swap(other, data->child);
	}
	obs_source_release(other);
}

obs_source_t *replace_media_source(obs_source_t *old_source)
{
	const std::string name = obs_source_get_name(old_source);
	obs_source_set_name(old_source, (name + " (old)").c_str());
	obs_source_t *player = obs_source_create(source_id, name.c_str(), nullptr, nullptr);
	if (!player) {
		obs_source_set_name(old_source, name.c_str());
		return nullptr;
	}

	obs_source_copy_filters(player, old_source);
	obs_source_set_volume(player, obs_source_get_volume(old_source));
	obs_source_set_balance_value(player, obs_source_get_balance_value(old_source));
	obs_source_set_muted(player, obs_source_muted(old_source));
	obs_source_set_sync_offset(player, obs_source_get_sync_offset(old_source));
	obs_source_set_audio_mixers(player, obs_source_get_audio_mixers(old_source));
	obs_source_set_monitoring_type(player, obs_source_get_monitoring_type(old_source));
	obs_source_set_flags(player, obs_source_get_flags(old_source));

	FindItems search{old_source, {}};
	obs_enum_scenes(find_in_scene, &search);
	for (obs_sceneitem_t *item : search.found) {
		replace_item(item, player);
		obs_sceneitem_release(item);
	}
	obs_source_remove(old_source);
	return player;
}

} // namespace playoutforge::player_source
