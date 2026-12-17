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

#include "preview-display.hpp"

#include <obs.h>
#include <graphics/graphics.h>
#include <graphics/vec4.h>

#include <QMetaObject>
#include <QMouseEvent>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace playoutforge {

PreviewDisplay::PreviewDisplay(QWidget *parent) : QWidget(parent)
{
	// Same attributes as OBS's own display widget: a native window that
	// Qt never paints into.
	setAttribute(Qt::WA_PaintOnScreen);
	setAttribute(Qt::WA_StaticContents);
	setAttribute(Qt::WA_NoSystemBackground);
	setAttribute(Qt::WA_OpaquePaintEvent);
	setAttribute(Qt::WA_DontCreateNativeAncestors);
	setAttribute(Qt::WA_NativeWindow);
	setMinimumSize(160, 90);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

PreviewDisplay::~PreviewDisplay()
{
	// After obs_display_destroy returns, the draw callback can no longer run.
	if (display_) {
		obs_display_destroy(display_);
		display_ = nullptr;
	}
	std::lock_guard lock(mutex_);
	obs_weak_source_release(weak_source_);
	weak_source_ = nullptr;
}

void PreviewDisplay::set_source(obs_source_t *source)
{
	obs_weak_source_t *weak = source ? obs_source_get_weak_source(source) : nullptr;
	std::lock_guard lock(mutex_);
	obs_weak_source_release(weak_source_);
	weak_source_ = weak;
}

QSize PreviewDisplay::pixel_size() const
{
	const qreal ratio = devicePixelRatioF();
	return QSize(static_cast<int>(std::lround(width() * ratio)), static_cast<int>(std::lround(height() * ratio)));
}

void PreviewDisplay::create_display()
{
	if (display_ || !windowHandle() || !windowHandle()->isExposed())
		return;

	const QSize size = pixel_size();
	gs_init_data info = {};
	info.cx = static_cast<uint32_t>(std::max(size.width(), 1));
	info.cy = static_cast<uint32_t>(std::max(size.height(), 1));
	info.format = GS_BGRA;
	info.zsformat = GS_ZS_NONE;
#ifdef _WIN32
	info.window.hwnd = reinterpret_cast<HWND>(windowHandle()->winId());
#endif

	display_ = obs_display_create(&info, 0x000000);
	if (display_)
		obs_display_add_draw_callback(display_, draw, this);
}

void PreviewDisplay::paintEvent(QPaintEvent *)
{
	create_display();
}

void PreviewDisplay::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	create_display();
}

void PreviewDisplay::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	create_display();
	if (display_ && isVisible()) {
		const QSize size = pixel_size();
		obs_display_resize(display_, static_cast<uint32_t>(std::max(size.width(), 1)),
				   static_cast<uint32_t>(std::max(size.height(), 1)));
	}
}

void PreviewDisplay::moveEvent(QMoveEvent *event)
{
	QWidget::moveEvent(event);
	if (display_)
		obs_display_update_color_space(display_);
}

void PreviewDisplay::mouseDoubleClickEvent(QMouseEvent *event)
{
	emit double_clicked();
	event->accept();
}

void PreviewDisplay::capture_frame(std::function<void(const QImage &)> done)
{
	std::lock_guard lock(mutex_);
	capture_done_ = std::move(done);
}

void PreviewDisplay::draw(void *param, uint32_t cx, uint32_t cy)
{
	static_cast<PreviewDisplay *>(param)->render(cx, cy);
}

// Runs on the OBS graphics thread.
void PreviewDisplay::render(uint32_t cx, uint32_t cy)
{
	obs_source_t *source = nullptr;
	std::function<void(const QImage &)> capture;
	{
		std::lock_guard lock(mutex_);
		if (weak_source_)
			source = obs_weak_source_get_source(weak_source_);
		capture.swap(capture_done_);
	}

	const uint32_t source_cx = source ? obs_source_get_width(source) : 0;
	const uint32_t source_cy = source ? obs_source_get_height(source) : 0;

	if (capture) {
		QImage frame = (source && source_cx && source_cy) ? grab_source_frame(source) : QImage();
		QMetaObject::invokeMethod(this, [capture, frame] { capture(frame); }, Qt::QueuedConnection);
	}

	if (!source || !source_cx || !source_cy || !cx || !cy) {
		obs_source_release(source);
		return;
	}

	double scale = 1.0;
	switch (scaling_.load()) {
	case PreviewScaling::fit:
		scale = std::min(double(cx) / source_cx, double(cy) / source_cy);
		break;
	case PreviewScaling::fill:
		scale = std::max(double(cx) / source_cx, double(cy) / source_cy);
		break;
	case PreviewScaling::original:
		scale = 1.0;
		break;
	}
	const int view_cx = static_cast<int>(std::lround(source_cx * scale));
	const int view_cy = static_cast<int>(std::lround(source_cy * scale));
	const int x = (static_cast<int>(cx) - view_cx) / 2;
	const int y = (static_cast<int>(cy) - view_cy) / 2;

	gs_viewport_push();
	gs_projection_push();
	gs_ortho(0.0f, float(source_cx), 0.0f, float(source_cy), -100.0f, 100.0f);
	gs_set_viewport(x, y, view_cx, view_cy);
	obs_source_video_render(source);
	gs_projection_pop();
	gs_viewport_pop();

	obs_source_release(source);
}

// Runs on the OBS graphics thread.
QImage PreviewDisplay::grab_source_frame(obs_source_t *source)
{
	const uint32_t width = obs_source_get_width(source);
	const uint32_t height = obs_source_get_height(source);
	QImage image;

	gs_texrender_t *texrender = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
	gs_stagesurf_t *stage = gs_stagesurface_create(width, height, GS_BGRA);
	if (texrender && stage && gs_texrender_begin(texrender, width, height)) {
		vec4 clear;
		vec4_zero(&clear);
		gs_clear(GS_CLEAR_COLOR, &clear, 0.0f, 0);
		gs_ortho(0.0f, float(width), 0.0f, float(height), -100.0f, 100.0f);
		gs_blend_state_push();
		gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
		obs_source_video_render(source);
		gs_blend_state_pop();
		gs_texrender_end(texrender);

		gs_stage_texture(stage, gs_texrender_get_texture(texrender));
		uint8_t *data = nullptr;
		uint32_t linesize = 0;
		if (gs_stagesurface_map(stage, &data, &linesize)) {
			image = QImage(static_cast<int>(width), static_cast<int>(height), QImage::Format_RGB32);
			for (uint32_t row = 0; row < height; ++row)
				std::memcpy(image.scanLine(static_cast<int>(row)), data + row * linesize, width * 4);
			gs_stagesurface_unmap(stage);
		}
	}
	gs_stagesurface_destroy(stage);
	gs_texrender_destroy(texrender);
	return image;
}

} // namespace playoutforge
