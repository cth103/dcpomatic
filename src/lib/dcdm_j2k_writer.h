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


/** @file  src/lib/dcdm_j2k_writer.h
 *  @brief Writer of lossless JPEG 2000 images for a DCDM.
 */


#ifndef DCPOMATIC_DCDM_J2K_WRITER_H
#define DCPOMATIC_DCDM_J2K_WRITER_H


#include <dcp/types.h>
#include <boost/filesystem.hpp>
#include <cstdint>
#include <memory>


namespace dcp {
	class OpenJPEGImage;
}


/** @return the Rsiz of a DCDM packed image of this size and frame rate: the 2K, 4K or 8K IMF
 *  single/multi-tile reversible profile of SMPTE ST 2067-40 Annex D (the smallest that holds
 *  the image), the lowest Mainlevel whose sample rate is enough, and Sublevel 0.
 */
uint16_t dcdm_j2k_rsiz(dcp::Size size, int frame_rate);


/** Write a 12-bit X'Y'Z' image as a mathematically lossless JPEG 2000 codestream,
 *  following SMPTE ST 428-24 (DCDM packed image) as far as OpenJPEG allows.
 *
 *  ST 428-24 requires the encoding constraints of SMPTE ST 2067-40, whose Annex D sets an
 *  ISO/IEC 15444-1 IMF reversible profile when the part 1 block coder is used.  That profile
 *  fixes 32x32 code-blocks, CPRL progression, one tile-part per component, precincts of
 *  256x256 (128x128 at the lowest resolution) and at most 4 decomposition levels below 2048
 *  pixels wide (5 from 2048), with a TLM marker.  ST 428-24 recommends RPCL progression, but
 *  only as a "should", which the profile overrides.  The COM marker
 *  "SMPTE DCDM X'Y'Z' image as defined in SMPTE ST 428-1" is written.
 *
 *  The High-Throughput block coder that ST 428-24 recommends (Pcap15 = 1) is not used,
 *  because OpenJPEG cannot encode it; the part 1 block coder is still lossless.
 *
 *  @param frame_rate frames per second of the image sequence, for the profile's Mainlevel.
 *  @throw EncodeError if encoding fails, or if OpenJPEG did not write the profile.
 */
void write_lossless_j2k(boost::filesystem::path const& path, std::shared_ptr<const dcp::OpenJPEGImage> xyz, int frame_rate);


#endif
