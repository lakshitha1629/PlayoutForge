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

struct obs_source;
typedef struct obs_source obs_source_t;

// The OBS source type behind "PlayoutForge Player". It shows the picture of
// whichever media source it is given, so that the next item can be opened in
// another source and swapped in without a gap. Users position and filter this
// one source; its audio is delivered by MediaClip.
namespace playoutforge::player_source {

inline constexpr const char *source_id = "playoutforge_player";

// Call once while the module loads, before OBS loads its scenes.
void register_type();

[[nodiscard]] bool is_player(obs_source_t *source);

// Shows `child`, or nothing when it is null. Keeps a reference to it.
void set_child(obs_source_t *player, obs_source_t *child);

// Earlier versions used a Media Source as the player. Creates a player source
// with its name, and puts it in the place of `old_source` in every scene with
// the same transform, filters and audio settings. Returns a new reference, or
// null if the source could not be created.
[[nodiscard]] obs_source_t *replace_media_source(obs_source_t *old_source);

} // namespace playoutforge::player_source
