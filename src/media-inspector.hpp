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

#include <playoutforge/core/media_library.hpp>

#include <QImage>
#include <QObject>
#include <QString>
#include <QThreadPool>

#include <filesystem>
#include <set>
#include <string>

namespace playoutforge {

struct InspectionResult {
	std::string id;
	std::string path;
	core::MediaStatus status = core::MediaStatus::pending;
	std::string detail;
	core::MediaMetadata metadata;
	std::string fingerprint;
	bool has_thumbnail = false;
};

// Reads file metadata and generates thumbnails from the media content on
// background threads, so OBS rendering and the UI never wait for disk or
// decoders. On Windows it uses the Shell property system and thumbnail
// providers (the same ones Explorer uses), which keeps the plugin independent
// of the FFmpeg version bundled with OBS.
//
// Thumbnails are cached as PNG files named after the asset id.
class MediaInspector final : public QObject {
	Q_OBJECT

public:
	MediaInspector(std::filesystem::path thumbnail_dir, QObject *parent = nullptr);
	~MediaInspector() override;

	// Queues an inspection. Requests for an asset already being inspected are ignored.
	// `thumbnail` = false keeps an existing cached thumbnail and only refreshes
	// the status and metadata.
	void inspect(const core::MediaAsset &asset, bool thumbnail = true);
	[[nodiscard]] int pending() const noexcept { return static_cast<int>(in_flight_.size()); }

	[[nodiscard]] QString thumbnail_file(const std::string &id) const;
	// Stores a thumbnail produced elsewhere (for example a chosen poster frame).
	bool store_thumbnail(const std::string &id, const QImage &image) const;
	void remove_thumbnail(const std::string &id) const;

signals:
	void inspected(const playoutforge::InspectionResult &result);
	void busy_changed(int pending);

private:
	void finish(InspectionResult result);

	std::filesystem::path thumbnail_dir_;
	QThreadPool pool_;
	std::set<std::string> in_flight_;
};

} // namespace playoutforge
