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


/** @file  src/lib/dcdm_verify.h
 *  @brief Check a DCDM, and a DCDM auxiliary folder, that DCP-o-matic wrote.
 */


#ifndef DCPOMATIC_DCDM_VERIFY_H
#define DCPOMATIC_DCDM_VERIFY_H


#include <boost/filesystem.hpp>
#include <boost/optional.hpp>
#include <dcp/verify_report.h>
#include <string>
#include <utility>
#include <vector>


struct DCDMVerification
{
	/** One line for everything that is wrong; empty if the DCDM is good */
	std::vector<std::string> problems;
	int files_checked = 0;

	bool ok() const {
		return problems.empty();
	}
};


/** Check a DCDM against what DCDM_INFO.txt says and the standards it names, working on all cores:
 *  - pictures: every reel has the head leader and the frames of action, with contiguous 8-digit names; each
 *    JPEG 2000 codestream is a 3-component 12-bit image of the right size with the IMF reversible profile
 *    (SMPTE ST 2067-40 Annex D), the reversible 5/3 wavelet, CPRL progression, 32x32 code-blocks and a TLM marker
 *    (SMPTE ST 428-24); each picture file is whole;
 *  - sound: every WAV is 24-bit linear PCM mono at the rate DCDM_INFO.txt gives, as long as leader + action + tail,
 *    with the two-pop and the tail pop of RP 428-4 5.2.4 where they belong and silence in the rest of the leader and tail;
 *  - Atmos: each reel that DCDM_INFO.txt says has Atmos has an atmos.mxf of the length of leader + action;
 *  - text: each XML file is well formed and every font it names (LoadFont URI) is beside it.
 *
 *  @param manifest if given, a file of lines `sha256  size  path` (path relative to @param dcdm): every file listed
 *  must exist with that size and SHA-256 and every file of the DCDM must be listed.  A file that several DCDMs share
 *  as hard links is read once.
 */
DCDMVerification dcdm_verify(boost::filesystem::path dcdm, boost::optional<boost::filesystem::path> manifest = boost::none);

/** Check a DCDM auxiliary folder: AUXILIAR_INFO.txt exists, every file it names exists, and every file of the folder
 *  is named by it.  @param manifest as for dcdm_verify().
 */
DCDMVerification dcdm_verify_auxiliary(boost::filesystem::path auxiliary, boost::optional<boost::filesystem::path> manifest = boost::none);


/** @return true if @param folder is something for dcdm_verify_folder(): a DCDM, whole or not, or an auxiliary folder.
 *  A folder that also holds a DCP is not, so that the DCP is what gets checked.
 */
bool dcdm_can_verify(boost::filesystem::path folder);

/** @return every folder that dcdm_can_verify(), in path order: @param folder or, if it is not one, those inside it, without following links.
 *  The paths are absolute, with no slash at the end.
 */
std::vector<boost::filesystem::path> dcdm_find(boost::filesystem::path folder);

/** Check @param folder with dcdm_verify_auxiliary() if it is an auxiliary folder, or dcdm_verify() */
DCDMVerification dcdm_verify_folder(boost::filesystem::path folder, boost::optional<boost::filesystem::path> manifest = boost::none);

/** Write a report of the verification of some folders */
void dcdm_verify_report(std::vector<std::pair<boost::filesystem::path, DCDMVerification>> const& results, dcp::Formatter& formatter);


/** Write @param manifest: one line `sha256  size  path` (path relative to @param root, with `/`) for every file under
 *  @param root, in path order.  A file shared as hard links is read once.
 */
void dcdm_write_manifest(boost::filesystem::path root, boost::filesystem::path manifest);


#endif
