/*
    Copyright (C) 2012-2021 Carl Hetherington <cth@carlh.net>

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


#include "j2k_sync_encoder_thread.h"
#include <dcp/data.h>


class DCPVideo;


/** Thread for encoding with OpenJPEG.  This is mostly done on the CPU, but can
 *  also be GPU-acclerated when we are using the optional Metal encoder mode of
 *  the special OpenJPEG branch we use.
 */
class OpenJPEGJ2KEncoderThread : public J2KSyncEncoderThread
{
public:
	OpenJPEGJ2KEncoderThread(J2KEncoder& encoder);

	void log_thread_start() const override;
	std::shared_ptr<dcp::ArrayData> encode(DCPVideo const& frame) override;
};

