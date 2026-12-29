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


/** @file  src/lib/dcdm_leader.h
 *  @brief The head leader and sync pops of a DCDM reel.
 *
 *  SMPTE ST 428-24 7 requires each reel's image sequence to begin with an 8 second digital head
 *  leader, and RP 428-4 5.2.4 requires each audio file to start with it, to carry a one-frame
 *  "two-pop" 2 seconds before the first frame of action and a "tail pop" 2 seconds after the
 *  start of the last frame of action, and to end at least one frame after the tail pop.
 *
 *  The leader pictures are DCP-o-matic's own countdown design, not the SMPTE RP 428-6 leader
 *  (which SMPTE licenses): a picture start card, the numerals 8 to 3 with a sector sweeping once
 *  a second, a sync frame with a white disc and the numeral 2 on the two-pop, then black.
 */


#ifndef DCPOMATIC_DCDM_LEADER_H
#define DCPOMATIC_DCDM_LEADER_H


#include <dcp/types.h>
#include <memory>
#include <vector>


namespace dcp {
	class OpenJPEGImage;
}


/** @return frames of head leader before the first frame of action: 8 seconds */
int dcdm_leader_frames(int frame_rate);

/** @return the leader frame holding the two-pop, 2 seconds before the first frame of action */
int dcdm_sync_frame(int frame_rate);

/** @return frames of audio after the last frame of action: 2 seconds minus one frame of silence,
 *  the tail pop, and one more frame of silence.
 */
int dcdm_tail_frames(int frame_rate);

/** @return leader frame @param frame (0 to dcdm_leader_frames() - 1) as 12-bit X'Y'Z' of @param size,
 *  converted from Rec. 709 as DCP-o-matic converts pictures for a DCP.
 */
std::shared_ptr<dcp::OpenJPEGImage> dcdm_leader_picture(int frame, int frame_rate, dcp::Size size);

/** @return the audio of the head leader for one channel: silence with the two-pop */
std::vector<float> dcdm_leader_audio(int frame_rate, int sample_rate);

/** @return the audio after the last frame of action for one channel: silence with the tail pop */
std::vector<float> dcdm_tail_audio(int frame_rate, int sample_rate);


#endif
