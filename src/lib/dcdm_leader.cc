/*
    Copyright (C) 2026 Carl Hetherington <cth@carlh.net>

    This file is part of DCP-o-matic.

    DCP-o-matic is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    DCP-o-matic is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with DCP-o-matic.  If not, see <http://www.gnu.org/licenses/>.

*/


#include "dcdm_leader.h"
#include "dcpomatic_assert.h"
#include <dcp/colour_conversion.h>
#include <dcp/openjpeg_image.h>
#include <dcp/rgb_xyz.h>
#include <dcp/warnings.h>
LIBDCP_DISABLE_WARNINGS
#include <pango/pangocairo.h>
LIBDCP_ENABLE_WARNINGS
#include <cairo.h>
#include <cmath>
#include <string>


using std::shared_ptr;
using std::string;
using std::vector;


int
dcdm_leader_frames(int frame_rate)
{
	return 8 * frame_rate;
}


int
dcdm_sync_frame(int frame_rate)
{
	return 6 * frame_rate;
}


int
dcdm_tail_frames(int frame_rate)
{
	return 2 * frame_rate + 1;
}


/** Draw @param text centred on (@param x, @param y) with its height about @param height pixels */
static
void
centred_text(cairo_t* cairo, string const& text, double x, double y, double height)
{
	auto layout = pango_cairo_create_layout(cairo);
	auto font = pango_font_description_from_string("Liberation Sans Bold");
	pango_font_description_set_absolute_size(font, height * PANGO_SCALE);
	pango_layout_set_font_description(layout, font);
	pango_layout_set_text(layout, text.c_str(), -1);
	PangoRectangle ink;
	pango_layout_get_pixel_extents(layout, &ink, nullptr);
	cairo_move_to(cairo, x - ink.x - ink.width / 2.0, y - ink.y - ink.height / 2.0);
	pango_cairo_show_layout(cairo, layout);
	pango_font_description_free(font);
	g_object_unref(layout);
}


shared_ptr<dcp::OpenJPEGImage>
dcdm_leader_picture(int frame, int frame_rate, dcp::Size size)
{
	DCPOMATIC_ASSERT(frame >= 0 && frame < dcdm_leader_frames(frame_rate));

	auto surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, size.width, size.height);
	auto cairo = cairo_create(surface);
	cairo_set_source_rgb(cairo, 0, 0, 0);
	cairo_paint(cairo);

	double const x = size.width / 2.0;
	double const y = size.height / 2.0;
	double const radius = 0.34 * size.height;
	int const numeral = 8 - frame / frame_rate;

	if (frame == 0) {
		cairo_set_source_rgb(cairo, 0.18, 0.18, 0.18);
		cairo_paint(cairo);
		cairo_set_source_rgb(cairo, 1, 1, 1);
		centred_text(cairo, "PICTURE START", x, y - 0.05 * size.height, 0.13 * size.height);
		cairo_set_source_rgb(cairo, 0.7, 0.7, 0.7);
		centred_text(cairo, "DCDM HEAD LEADER  8 s", x, y + 0.12 * size.height, 0.045 * size.height);
	} else if (numeral >= 3) {
		/* A sector sweeps clockwise from 12 o'clock over each second */
		double const start = -M_PI / 2;
		double const angle = 2 * M_PI * (frame % frame_rate + 1) / frame_rate;
		cairo_set_source_rgb(cairo, 0.28, 0.28, 0.32);
		cairo_move_to(cairo, x, y);
		cairo_arc(cairo, x, y, radius, start, start + angle);
		cairo_close_path(cairo);
		cairo_fill(cairo);
		cairo_set_source_rgb(cairo, 1, 1, 1);
		cairo_set_line_width(cairo, 0.008 * size.height);
		cairo_arc(cairo, x, y, radius, 0, 2 * M_PI);
		cairo_stroke(cairo);
		centred_text(cairo, std::to_string(numeral), x, y, 0.42 * size.height);
	} else if (frame == dcdm_sync_frame(frame_rate)) {
		cairo_set_source_rgb(cairo, 1, 1, 1);
		cairo_arc(cairo, x, y, radius, 0, 2 * M_PI);
		cairo_fill(cairo);
		cairo_set_source_rgb(cairo, 0, 0, 0);
		centred_text(cairo, "2", x, y, 0.42 * size.height);
	}
	/* Otherwise black until the first frame of action */

	cairo_surface_flush(surface);
	auto const stride = cairo_image_surface_get_stride(surface);
	auto const data = cairo_image_surface_get_data(surface);
	vector<uint16_t> rgb(static_cast<size_t>(size.width) * size.height * 3);
	for (int row = 0; row < size.height; ++row) {
		auto in = reinterpret_cast<uint32_t const*>(data + row * stride);
		auto out = rgb.data() + static_cast<size_t>(row) * size.width * 3;
		for (int column = 0; column < size.width; ++column) {
			out[column * 3] = static_cast<uint16_t>(((in[column] >> 16) & 0xff) * 257);
			out[column * 3 + 1] = static_cast<uint16_t>(((in[column] >> 8) & 0xff) * 257);
			out[column * 3 + 2] = static_cast<uint16_t>((in[column] & 0xff) * 257);
		}
	}
	cairo_destroy(cairo);
	cairo_surface_destroy(surface);

	return dcp::rgb_to_xyz(reinterpret_cast<uint8_t const*>(rgb.data()), size, size.width * 6, dcp::ColourConversion::rec709_to_xyz());
}


/** Write one frame of 1kHz sine at -20dBFS (peak) into @param out, starting at zero phase */
static
void
pop(float* out, int samples, int sample_rate)
{
	for (int i = 0; i < samples; ++i) {
		out[i] = static_cast<float>(0.1 * std::sin(2 * M_PI * 1000 * i / sample_rate));
	}
}


vector<float>
dcdm_leader_audio(int frame_rate, int sample_rate)
{
	int const frame = sample_rate / frame_rate;
	vector<float> audio(static_cast<size_t>(dcdm_leader_frames(frame_rate)) * frame, 0);
	pop(audio.data() + static_cast<size_t>(dcdm_sync_frame(frame_rate)) * frame, frame, sample_rate);
	return audio;
}


vector<float>
dcdm_tail_audio(int frame_rate, int sample_rate)
{
	int const frame = sample_rate / frame_rate;
	vector<float> audio(static_cast<size_t>(dcdm_tail_frames(frame_rate)) * frame, 0);
	/* The tail pop starts 2 seconds after the start of the last frame of action */
	pop(audio.data() + static_cast<size_t>(2 * frame_rate - 1) * frame, frame, sample_rate);
	return audio;
}
