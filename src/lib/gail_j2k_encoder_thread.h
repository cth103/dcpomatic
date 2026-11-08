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


/** @file  src/lib/gail_j2k_encoder_thread.h
 *  @brief JPEG 2000 encoding on the GPU with Gail (libgail).
 *
 *  Each thread converts its frame to X'Y'Z' exactly as the CPU path does
 *  (DCPVideo::convert_to_xyz), then hands it to one Gail encoder shared by all
 *  threads, which spreads the frames over every GPU. A frame Gail cannot encode, or
 *  whose codestream is below DCP-o-matic's minimum size, is encoded on the CPU
 *  instead, so the result is never worse than without Gail.
 */


#ifndef DCPOMATIC_GAIL_J2K_ENCODER_THREAD_H
#define DCPOMATIC_GAIL_J2K_ENCODER_THREAD_H


#include "j2k_sync_encoder_thread.h"
#include <dcp/types.h>
#include <boost/thread/mutex.hpp>
#include <memory>
#include <string>
#include <vector>


class Film;
struct gail_encoder;


/** One Gail encoder, set up from the film the first time a frame needs it */
class GailContext
{
public:
	explicit GailContext(std::shared_ptr<const Film> film);
	~GailContext();

	GailContext(GailContext const&) = delete;
	GailContext& operator=(GailContext const&) = delete;

	/** @return codestream, or nullptr if the frame should be encoded on the CPU */
	std::shared_ptr<dcp::ArrayData> encode(DCPVideo const& frame);

private:
	bool start(dcp::Size size);

	mutable boost::mutex _mutex;
	gail_encoder* _encoder = nullptr;
	bool _unusable = false;
	dcp::Size _size;
	bool _four_k;
	int _frames_per_second;
	int64_t _bit_rate;
	bool _three_d;
	std::vector<std::string> _devices; ///< GPU UUIDs from the preferences; empty for all
};


class GailJ2KEncoderThread : public J2KSyncEncoderThread
{
public:
	GailJ2KEncoderThread(J2KEncoder& encoder, GailContext& context);

	void log_thread_start() const override;
	std::shared_ptr<dcp::ArrayData> encode(DCPVideo const& frame) override;

private:
	GailContext& _context;
};


#endif
