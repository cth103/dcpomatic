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


/** @file  src/lib/dcdm_auxiliary.h
 *  @brief Several versions of one picture without storing anything twice.
 *
 *  A DCDM is one composition (SMPTE ST 428 defines its files, not a folder of several versions), so a new DCDM is
 *  made only when the picture differs.  The other versions of a picture (a 5.1 mix, another language, other text)
 *  go into an auxiliary folder beside the DCDMs, which is not a DCDM: for each version it holds only the files
 *  that are not already (by the tests below) in the DCDM or in the folder, and AUXILIAR_INFO.txt lists, version by
 *  version, the file to take for every channel, Atmos and text file of every reel.
 *
 *  Layout: <auxiliary>/<DCDM folder name>/reel_NN/{audio,subtitles,captions}-<version>/... or atmos-<version>.mxf, and AUXILIAR_INFO.txt.
 */


#ifndef DCPOMATIC_DCDM_AUXILIARY_H
#define DCPOMATIC_DCDM_AUXILIARY_H


#include <dcp/types.h>
#include <boost/filesystem.hpp>
#include <boost/optional.hpp>
#include <set>
#include <string>
#include <vector>


/** What DCDM_INFO.txt says about a DCDM that DCP-o-matic wrote */
struct DCDMInfo
{
	bool j2k = false;
	int leader = 0;
	dcp::Size size;
	int frame_rate = 0;
	bool three_d = false;
	/** Frames of action of each reel (the leader not counted) */
	std::vector<int> reel_frames;
	/** ST 428-12 labels of the WAV files in each reel's audio/ */
	std::vector<std::string> channels;
	int sample_rate = 0;
	bool atmos = false;
	/** Numbers (from 1) of the reels that have Atmos; empty if DCDM_INFO.txt was written before it gave them */
	std::set<int> atmos_reels;
	/** `file name = track name' of each closed caption track */
	std::vector<std::string> tracks;
};

/** @throw std::runtime_error if @param dcdm has no DCDM_INFO.txt */
DCDMInfo dcdm_read_info(boost::filesystem::path dcdm);

/** @return the reel folders of a DCDM in order: reel_NN, or the DCDM folder itself for a single reel */
std::vector<boost::filesystem::path> dcdm_reel_directories(boost::filesystem::path dcdm);

/** @return true if @param path has the name of a DCDM picture: a JPEG 2000 codestream or a DPX file, not hidden */
bool dcdm_is_picture(boost::filesystem::path path);

/** @return the canonical path of @param path, a file or a folder which need not exist, with no slash at its end */
boost::filesystem::path dcdm_canonical_path(boost::filesystem::path const& path);

/** @return the whole of @param path.  @throw std::exception if any of it cannot be read */
std::string dcdm_read_file(boost::filesystem::path path);

/** Write a whole file, checking every write.  @throw FileError */
void dcdm_write_file(boost::filesystem::path path, std::string const& contents);

/** @return where the samples of a WAV file start (after the RIFF header and each chunk before the data chunk, fmt and
 *  bext for the files DCP-o-matic writes), or none if @param path has no data chunk.  Files from before DCP-o-matic wrote the
 *  bext chunk have the samples at 44.
 */
boost::optional<size_t> dcdm_wav_data_offset(boost::filesystem::path path);

/** @return true if two DCDM WAV files have the same format and length and no sample differs by more than 1 LSB.
 *  Encoding the same mix twice can round some samples differently by 1 LSB; that is still the same mix.
 */
bool dcdm_same_sound(boost::filesystem::path a, boost::filesystem::path b);

/** @return true if two Atmos MXFs have the same number of frames and every frame is byte-identical
 *  (the asset IDs may differ)
 */
bool dcdm_same_atmos(boost::filesystem::path a, boost::filesystem::path b);

/** @return true if two text XML files are the same apart from their asset ID and issue date */
bool dcdm_same_text(boost::filesystem::path a, boost::filesystem::path b);

/** Move a version, exported as a DCDM with the same pictures into @param version, into @param auxiliary as a version of
 *  the picture of @param dcdm called @param name.  Each WAV, Atmos MXF, text XML and font that is already in the
 *  DCDM or in the auxiliary folder (by the tests above) is not stored again.  AUXILIAR_INFO.txt gets the version's
 *  entry.  @param version is removed.
 *  @throw std::runtime_error if the version's pictures, frame rate, head leader or reels are not the DCDM's, the name
 *  is already used or a file cannot be written; the version and the index are not changed then.
 *  It also throws if the version was added but its folder could not be deleted, and says so.
 */
void dcdm_add_version(boost::filesystem::path dcdm, boost::filesystem::path version, boost::filesystem::path auxiliary, std::string name);

/** Replace each picture file of @param other that is byte-identical to the file of the same name in @param dcdm
 *  with a hard link to it, so that two DCDMs of almost the same picture store their common frames once.
 *  @return the number of files that are now shared.
 */
int dcdm_link_identical_pictures(boost::filesystem::path dcdm, boost::filesystem::path other);


#endif
