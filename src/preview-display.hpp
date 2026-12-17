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

#include <QImage>
#include <QWidget>

#include <atomic>
#include <functional>
#include <mutex>

struct obs_display;
typedef struct obs_display obs_display_t;
struct obs_source;
typedef struct obs_source obs_source_t;
struct obs_weak_source;
typedef struct obs_weak_source obs_weak_source_t;

namespace playoutforge {

enum class PreviewScaling { fit, fill, original };

// Native surface that draws one OBS source through its own obs_display.
// Drawing a source here does not make it part of the programme output.
class PreviewDisplay final : public QWidget {
	Q_OBJECT

public:
	explicit PreviewDisplay(QWidget *parent = nullptr);
	~PreviewDisplay() override;

	// Holds only a weak reference; pass nullptr to show nothing.
	void set_source(obs_source_t *source);
	void set_scaling(PreviewScaling scaling) noexcept { scaling_.store(scaling); }
	[[nodiscard]] PreviewScaling scaling() const noexcept { return scaling_.load(); }

	// Renders the current frame at the source's native size on the graphics
	// thread and delivers it on the UI thread (a null image if there is no frame).
	void capture_frame(std::function<void(const QImage &)> done);

	QPaintEngine *paintEngine() const override { return nullptr; }

signals:
	void double_clicked();

protected:
	void paintEvent(QPaintEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void moveEvent(QMoveEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
	void create_display();
	[[nodiscard]] QSize pixel_size() const;
	static void draw(void *param, uint32_t cx, uint32_t cy);
	void render(uint32_t cx, uint32_t cy);
	QImage grab_source_frame(obs_source_t *source);

	obs_display_t *display_ = nullptr;
	std::mutex mutex_;
	obs_weak_source_t *weak_source_ = nullptr;
	std::atomic<PreviewScaling> scaling_{PreviewScaling::fit};
	std::function<void(const QImage &)> capture_done_; // guarded by mutex_
};

} // namespace playoutforge
