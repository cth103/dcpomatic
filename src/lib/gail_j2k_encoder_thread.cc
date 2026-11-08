/*
    Copyright (C) 2026 The Gail authors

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


#include "config.h"
#include "cross.h"
#include "dcp_video.h"
#include "dcpomatic_log.h"
#include "film.h"
#include "gail_j2k_encoder_thread.h"
#include "util.h"
#include "video_encoding.h"
#include <dcp/array_data.h>
#include <gail/gail.h>
#include <vector>

#include "i18n.h"


using std::make_shared;
using std::shared_ptr;
using std::vector;


/** Frames smaller than this are re-encoded with added noise by the CPU path (see
 *  DCPVideo::encode_locally()); Gail hands those frames to it.
 */
static int const minimum_frame_size = 16384;


static void
gail_log(void*, gail_log_level level, char const* message)
{
	if (level == GAIL_LOG_ERROR) {
		LOG_ERROR("Gail: {}", message);
	} else if (level == GAIL_LOG_WARNING) {
		LOG_WARNING("Gail: {}", message);
	} else {
		LOG_GENERAL("Gail: {}", message);
	}
}


GailContext::GailContext(shared_ptr<const Film> film)
	: _four_k(film->resolution() == Resolution::FOUR_K)
	, _frames_per_second(film->video_frame_rate())
	, _bit_rate(film->video_bit_rate(VideoEncoding::JPEG2000))
	, _three_d(film->three_d())
	, _devices(Config::instance()->gail_gpu_devices())
{

}


GailContext::~GailContext()
{
	gail_encoder_destroy(_encoder);
}


bool
GailContext::start(dcp::Size size)
{
	gail_config config;
	gail_config_defaults(&config);
	config.profile = _four_k ? GAIL_PROFILE_4K : GAIL_PROFILE_2K;

	/* The DCP container must be one of Gail's; anything else is left to the CPU */
	bool found = false;
	for (auto container: { GAIL_CONTAINER_FLAT, GAIL_CONTAINER_SCOPE, GAIL_CONTAINER_FULL }) {
		int width, height;
		gail_container_size(config.profile, container, &width, &height);
		if (width == size.width && height == size.height) {
			config.container = container;
			found = true;
		}
	}
	if (!found) {
		LOG_WARNING("Gail cannot encode {}x{} frames; using the CPU", size.width, size.height);
		return false;
	}

	config.fps = _frames_per_second;
	config.max_mbps = _bit_rate / 1e6;
	config.stereo = _three_d ? 1 : 0;
	config.input.format = GAIL_PIX_XYZ12;
	config.input.width = size.width;
	config.input.height = size.height;
	config.log = gail_log;
	config.log_level = GAIL_LOG_INFO;

	vector<char const*> ids;
	for (auto const& id: _devices) {
		ids.push_back(id.c_str());
	}
	config.device_ids = ids.data();
	config.num_device_ids = static_cast<int>(ids.size());

	if (gail_encoder_create(&config, &_encoder) != GAIL_OK) {
		LOG_ERROR("Could not start Gail ({}); using the CPU", gail_last_error());
		return false;
	}

	LOG_GENERAL("Gail {} encoding {}x{} at {} fps, {} Mbit/s{}, on {}", gail_version_string(), size.width, size.height,
		    _frames_per_second, _bit_rate / 1000000, _three_d ? " (3D)" : "", gail_encoder_devices(_encoder));
	return true;
}


shared_ptr<dcp::ArrayData>
GailContext::encode(DCPVideo const& frame)
{
	auto const size = frame.get_size();
	{
		boost::mutex::scoped_lock lm(_mutex);
		if (_unusable) {
			return {};
		}
		if (!_encoder) {
			_size = size;
			if (!start(size)) {
				_unusable = true;
				return {};
			}
		}
		if (size != _size) {
			return {};
		}
	}

	vector<uint16_t> xyz(static_cast<size_t>(size.width) * size.height * 3);
	frame.convert_to_xyz(xyz.data());
	if (!frame.has_colour_conversion()) {
		/* X'Y'Z' sources are passed through as AV_PIX_FMT_XYZ12LE, codes in the top 12 bits */
		for (auto& v: xyz) {
			v >>= 4;
		}
	}

	gail_frame input = {};
	input.data[0] = xyz.data();
	gail_packet packet;
	if (gail_encoder_encode(_encoder, &input, &packet) != GAIL_OK) {
		LOG_ERROR("Gail could not encode frame {} ({}); using the CPU", frame.index(), gail_last_error());
		return {};
	}

	shared_ptr<dcp::ArrayData> data;
	if (packet.size >= static_cast<size_t>(minimum_frame_size)) {
		data = make_shared<dcp::ArrayData>(packet.data, static_cast<int>(packet.size));
	}
	gail_packet_free(&packet);
	return data;
}


GailJ2KEncoderThread::GailJ2KEncoderThread(J2KEncoder& encoder, GailContext& context)
	: J2KSyncEncoderThread(encoder)
	, _context(context)
{

}


void
GailJ2KEncoderThread::log_thread_start() const
{
	start_of_thread("GailJ2KEncoder");
	LOG_TIMING("start-encoder-thread thread={} server=gail", thread_id());
}


shared_ptr<dcp::ArrayData>
GailJ2KEncoderThread::encode(DCPVideo const& frame)
{
	if (auto data = _context.encode(frame)) {
		return data;
	}

	try {
		return make_shared<dcp::ArrayData>(frame.encode_locally());
	} catch (std::exception& e) {
		LOG_ERROR(N_("Local encode failed ({})"), e.what());
	}

	return {};
}
