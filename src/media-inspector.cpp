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

#include "media-inspector.hpp"

#include "ui-helpers.hpp"

#include <QFile>
#include <QImageReader>
#include <QMetaObject>
#include <QRunnable>

#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <initguid.h>
#include <propkey.h>
#include <shobjidl.h>
#endif

namespace playoutforge {

namespace {

constexpr int thumbnail_size = 320;
constexpr std::size_t fingerprint_chunk = 64 * 1024;

// FNV-1a over the first and last 64 KiB plus the file size: cheap, and
// identical copies of a file always match.
std::string fingerprint_file(const std::filesystem::path &path, std::uintmax_t size)
{
	std::ifstream file(path, std::ios::binary);
	if (!file)
		return {};

	std::uint64_t hash = 1469598103934665603ull;
	auto mix = [&hash](const char *data, std::streamsize count) {
		for (std::streamsize i = 0; i < count; ++i) {
			hash ^= static_cast<unsigned char>(data[i]);
			hash *= 1099511628211ull;
		}
	};

	std::array<char, fingerprint_chunk> buffer{};
	file.read(buffer.data(), buffer.size());
	mix(buffer.data(), file.gcount());
	if (size > fingerprint_chunk * 2) {
		file.clear();
		file.seekg(static_cast<std::streamoff>(size - fingerprint_chunk));
		file.read(buffer.data(), buffer.size());
		mix(buffer.data(), file.gcount());
	}

	char text[48];
	std::snprintf(text, sizeof(text), "%llx-%016llx", static_cast<unsigned long long>(size),
		      static_cast<unsigned long long>(hash));
	return text;
}

#ifdef _WIN32
class ComScope {
public:
	ComScope() : result_(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
	~ComScope()
	{
		if (SUCCEEDED(result_))
			CoUninitialize();
	}
	ComScope(const ComScope &) = delete;
	ComScope &operator=(const ComScope &) = delete;

private:
	HRESULT result_;
};

template<typename T> void release(T *&object)
{
	if (object) {
		object->Release();
		object = nullptr;
	}
}

std::uint32_t read_uint32(IShellItem2 *item, const PROPERTYKEY &key)
{
	ULONG value = 0;
	return SUCCEEDED(item->GetUInt32(key, &value)) ? value : 0;
}

void read_shell_metadata(const std::filesystem::path &path, core::MediaKind kind, bool want_thumbnail,
			 core::MediaMetadata &metadata, QImage &thumbnail)
{
	IShellItem2 *item = nullptr;
	if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))))
		return;

	if (kind != core::MediaKind::image) {
		ULONGLONG duration = 0; // 100 ns units
		if (SUCCEEDED(item->GetUInt64(PKEY_Media_Duration, &duration)))
			metadata.duration_ms = static_cast<std::int64_t>(duration / 10'000);
		metadata.audio_channels = static_cast<int>(read_uint32(item, PKEY_Audio_ChannelCount));
		metadata.sample_rate = static_cast<int>(read_uint32(item, PKEY_Audio_SampleRate));
	}
	if (kind == core::MediaKind::video) {
		metadata.width = static_cast<int>(read_uint32(item, PKEY_Video_FrameWidth));
		metadata.height = static_cast<int>(read_uint32(item, PKEY_Video_FrameHeight));
		const std::uint32_t rate = read_uint32(item, PKEY_Video_FrameRate); // frames per 1000 s
		metadata.frame_rate = rate / 1000.0;
		metadata.bitrate = read_uint32(item, PKEY_Video_TotalBitrate);
	} else if (kind == core::MediaKind::audio) {
		metadata.bitrate = read_uint32(item, PKEY_Audio_EncodingBitrate);
	}

	if (want_thumbnail && thumbnail.isNull()) {
		IShellItemImageFactory *factory = nullptr;
		if (SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&factory)))) {
			HBITMAP bitmap = nullptr;
			// THUMBNAILONLY: never fall back to the file-type icon.
			if (SUCCEEDED(factory->GetImage(SIZE{thumbnail_size, thumbnail_size},
							SIIGBF_BIGGERSIZEOK | SIIGBF_THUMBNAILONLY, &bitmap)) &&
			    bitmap) {
				thumbnail = QImage::fromHBITMAP(bitmap);
				DeleteObject(bitmap);
			}
			release(factory);
		}
	}
	release(item);
}
#endif

InspectionResult inspect_file(const std::string &id, const std::string &utf8_path, core::MediaKind kind,
			      bool want_thumbnail, const std::filesystem::path &thumbnail_dir)
{
	InspectionResult result;
	result.id = id;
	result.path = utf8_path;
	const std::filesystem::path path(std::u8string(utf8_path.begin(), utf8_path.end()));

	std::error_code ec;
	if (!std::filesystem::exists(path, ec)) {
		result.status = core::MediaStatus::missing;
		result.detail = "File not found.";
		return result;
	}
	if (!std::filesystem::is_regular_file(path, ec)) {
		result.status = core::MediaStatus::unreadable;
		result.detail = "Not a regular file.";
		return result;
	}

	const std::uintmax_t size = std::filesystem::file_size(path, ec);
	result.metadata.file_size = ec ? 0 : static_cast<std::int64_t>(size);
	const auto write_time = std::filesystem::last_write_time(path, ec);
	if (!ec) {
		const auto system_time = std::chrono::clock_cast<std::chrono::system_clock>(write_time);
		result.metadata.modified =
			std::chrono::duration_cast<std::chrono::seconds>(system_time.time_since_epoch()).count();
	}

	result.fingerprint = fingerprint_file(path, size);
	if (result.fingerprint.empty()) {
		result.status = core::MediaStatus::unreadable;
		result.detail = "The file could not be opened. Check permissions or whether another program locks it.";
		return result;
	}

	QImage thumbnail;
	if (kind == core::MediaKind::image) {
		QImageReader reader(ui::from_path(path));
		reader.setAutoTransform(true);
		const QSize image_size = reader.size();
		if (image_size.isValid()) {
			result.metadata.width = image_size.width();
			result.metadata.height = image_size.height();
			if (want_thumbnail) {
				reader.setScaledSize(
					image_size.scaled(thumbnail_size, thumbnail_size, Qt::KeepAspectRatio));
				thumbnail = reader.read();
			}
		}
	}

#ifdef _WIN32
	{
		const ComScope com;
		read_shell_metadata(path, kind, want_thumbnail, result.metadata, thumbnail);
	}
#endif

	const bool has_metadata = kind == core::MediaKind::image
					  ? (result.metadata.width > 0 && result.metadata.height > 0)
					  : result.metadata.duration_ms > 0;
	if (has_metadata) {
		result.status = core::MediaStatus::ok;
	} else {
		result.status = core::MediaStatus::warning;
		result.detail =
			kind == core::MediaKind::image
				? "The image could not be decoded. It may be damaged or in an unsupported format."
				: "The duration could not be read. The file may be damaged or use a codec Windows "
				  "cannot read; preview it to check.";
	}

	if (!thumbnail.isNull()) {
		std::filesystem::create_directories(thumbnail_dir, ec);
		const QString file = ui::from_path(thumbnail_dir / (id + ".png"));
		result.has_thumbnail =
			thumbnail.scaled(thumbnail_size, thumbnail_size, Qt::KeepAspectRatio, Qt::SmoothTransformation)
				.save(file, "PNG");
	}
	return result;
}

} // namespace

MediaInspector::MediaInspector(std::filesystem::path thumbnail_dir, QObject *parent)
	: QObject(parent),
	  thumbnail_dir_(std::move(thumbnail_dir))
{
	// Two workers keep the disk busy without competing with OBS for CPU.
	pool_.setMaxThreadCount(2);
	pool_.setThreadPriority(QThread::LowPriority);
}

MediaInspector::~MediaInspector()
{
	pool_.clear();
	pool_.waitForDone();
}

void MediaInspector::inspect(const core::MediaAsset &asset, bool thumbnail)
{
	if (!in_flight_.insert(asset.id).second)
		return;
	emit busy_changed(pending());

	const std::string id = asset.id;
	const std::string path = asset.path;
	const core::MediaKind kind = asset.kind;
	const std::filesystem::path dir = thumbnail_dir_;
	pool_.start(QRunnable::create([this, id, path, kind, dir, thumbnail] {
		InspectionResult result;
		try {
			result = inspect_file(id, path, kind, thumbnail, dir);
		} catch (const std::exception &e) {
			result.id = id;
			result.path = path;
			result.status = core::MediaStatus::unreadable;
			result.detail = e.what();
		}
		// The destructor waits for all workers, so `this` is still alive here.
		QMetaObject::invokeMethod(this, [this, result] { finish(result); }, Qt::QueuedConnection);
	}));
}

void MediaInspector::finish(InspectionResult result)
{
	in_flight_.erase(result.id);
	emit inspected(result);
	emit busy_changed(pending());
}

QString MediaInspector::thumbnail_file(const std::string &id) const
{
	return ui::from_path(thumbnail_dir_ / (id + ".png"));
}

bool MediaInspector::store_thumbnail(const std::string &id, const QImage &image) const
{
	std::error_code ec;
	std::filesystem::create_directories(thumbnail_dir_, ec);
	return image.scaled(thumbnail_size, thumbnail_size, Qt::KeepAspectRatio, Qt::SmoothTransformation)
		.save(thumbnail_file(id), "PNG");
}

void MediaInspector::remove_thumbnail(const std::string &id) const
{
	QFile::remove(thumbnail_file(id));
}

} // namespace playoutforge
