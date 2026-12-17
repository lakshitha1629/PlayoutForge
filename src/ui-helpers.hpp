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

#include <obs-module.h>

#include <QAction>
#include <QByteArray>
#include <QString>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>

namespace playoutforge::ui {

// Brand colours used for status indicators.
inline constexpr const char *colour_primary = "#22D3EE";
inline constexpr const char *colour_success = "#22C55E";
inline constexpr const char *colour_warning = "#F59E0B";
inline constexpr const char *colour_error = "#EF4444";
inline constexpr const char *colour_muted = "#94A3B8";
inline constexpr const char *colour_surface = "#334155";

// Localised UI text from data/locale.
inline QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

inline QString from_utf8(const std::string &value)
{
	return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

inline std::string to_utf8(const QString &value)
{
	const QByteArray utf8 = value.toUtf8();
	return std::string(utf8.constData(), static_cast<std::size_t>(utf8.size()));
}

inline std::filesystem::path to_path(const QString &path)
{
	const QByteArray utf8 = path.toUtf8();
	return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

inline QString from_path(const std::filesystem::path &path)
{
	const std::u8string utf8 = path.u8string();
	return QString::fromUtf8(reinterpret_cast<const char *>(utf8.data()), static_cast<qsizetype>(utf8.size()));
}

// "m:ss" or "h:mm:ss".
inline QString format_time(std::int64_t ms)
{
	const std::int64_t total = std::max<std::int64_t>(ms, 0) / 1000;
	const std::int64_t hours = total / 3600;
	const std::int64_t minutes = (total / 60) % 60;
	const std::int64_t seconds = total % 60;
	if (hours > 0)
		return QString("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QChar('0')).arg(seconds, 2, 10, QChar('0'));
	return QString("%1:%2").arg(minutes).arg(seconds, 2, 10, QChar('0'));
}

// Compact countdown such as "45s", "12m 05s", "3h 20m" or "2d 4h".
inline QString format_countdown(std::int64_t seconds)
{
	seconds = std::max<std::int64_t>(seconds, 0);
	if (seconds < 60)
		return QString("%1s").arg(seconds);
	if (seconds < 3600)
		return QString("%1m %2s").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0'));
	if (seconds < 86400)
		return QString("%1h %2m").arg(seconds / 3600).arg((seconds / 60) % 60, 2, 10, QChar('0'));
	return QString("%1d %2h").arg(seconds / 86400).arg((seconds / 3600) % 24);
}

// Shows what an Undo or Redo action would affect, for example "Undo Move Items".
inline void update_undo_action(QAction *action, const char *key, bool enabled, const QString &label)
{
	action->setText(text(key).arg(label).trimmed());
	action->setEnabled(enabled);
}

} // namespace playoutforge::ui
