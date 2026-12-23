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


#include "dcdm_auxiliary.h"
#include "exceptions.h"
#include <dcp/array_data.h>
#include <dcp/atmos_asset.h>
#include <dcp/atmos_asset_reader.h>
#include <dcp/atmos_frame.h>
#include <dcp/file.h>
#include <dcp/filesystem.h>
#include <fmt/format.h>
#include <boost/algorithm/string.hpp>
#include <boost/regex.hpp>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <set>
#include <stdexcept>


using std::string;
using std::vector;


static string const info_file = "DCDM_INFO.txt";
static string const auxiliary_info_file = "AUXILIAR_INFO.txt";


static
dcp::File
open_to_read(boost::filesystem::path const& path)
{
	dcp::File file(path, "rb");
	if (!file) {
		throw OpenFileError(path, file.open_error(), OpenFileError::READ);
	}
	return file;
}


/** @return the number of bytes read, which is less than @param size only at the end of the file */
static
size_t
read_some(dcp::File& file, boost::filesystem::path const& path, void* data, size_t size)
{
	auto const read = file.read(data, 1, size);
	if (file.error()) {
		throw ReadFileError(path, errno);
	}
	return read;
}


/** @return the part of @param line after @param key, trimmed, if it starts with it */
static
bool
after(string const& line, string const& key, string& value)
{
	if (!boost::starts_with(line, key)) {
		return false;
	}
	value = boost::trim_copy(line.substr(key.size()));
	return true;
}


DCDMInfo
dcdm_read_info(boost::filesystem::path dcdm)
{
	auto const path = dcdm / info_file;
	if (!dcp::filesystem::exists(path)) {
		throw std::runtime_error(fmt::format("{} has no {}", dcdm.string(), info_file));
	}

	DCDMInfo info;
	vector<string> lines;
	boost::split(lines, dcdm_read_file(path), boost::is_any_of("\n"));
	bool in_reels = false;
	boost::regex const reel_line("^ +[0-9]+: ([0-9]+) frames, starts at frame");
	for (auto const& line: lines) {
		string value;
		boost::smatch match;
		if (in_reels && boost::regex_search(line, match, reel_line)) {
			info.reel_frames.push_back(std::stoi(match[1]));
			continue;
		}
		in_reels = false;
		if (after(line, "Format:", value)) {
			if (boost::starts_with(value, "Lossless JPEG 2000")) {
				info.j2k = true;
			} else if (boost::starts_with(value, "WAV")) {
				boost::smatch hz;
				if (boost::regex_search(value, hz, boost::regex("([0-9]+) Hz"))) {
					info.sample_rate = std::stoi(hz[1]);
				}
			}
		} else if (after(line, "Head leader:", value)) {
			info.leader = std::atoi(value.c_str());
		} else if (after(line, "Size:", value)) {
			boost::smatch size;
			if (boost::regex_match(value, size, boost::regex("([0-9]+)x([0-9]+)"))) {
				info.size = dcp::Size(std::stoi(size[1]), std::stoi(size[2]));
			}
		} else if (after(line, "Frame rate:", value)) {
			info.frame_rate = std::atoi(value.c_str());
		} else if (after(line, "Stereoscopy:", value)) {
			info.three_d = boost::starts_with(value, "3D");
		} else if (after(line, "Reels:", value)) {
			in_reels = true;
		} else if (after(line, "Channels:", value)) {
			auto const end = value.find(" (");
			vector<string> channels;
			boost::split(channels, value.substr(0, end), boost::is_any_of(","));
			for (auto& channel: channels) {
				boost::trim(channel);
				info.channels.push_back(channel);
			}
		} else if (after(line, "Atmos:", value)) {
			info.atmos = boost::starts_with(value, "yes");
			boost::smatch reels;
			if (boost::regex_search(value, reels, boost::regex("atmos\\.mxf in reels ([0-9]+(, [0-9]+)*)"))) {
				vector<string> numbers;
				boost::split(numbers, reels[1].str(), boost::is_any_of(","));
				for (auto const& number: numbers) {
					info.atmos_reels.insert(std::atoi(number.c_str()));
				}
			}
		} else if (after(line, "  Track:", value)) {
			info.tracks.push_back(value);
		}
	}

	if (info.frame_rate <= 0 || info.sample_rate <= 0 || info.leader < 0 || info.reel_frames.empty() || info.channels.empty()) {
		throw std::runtime_error(fmt::format("{} is not a DCDM written by DCP-o-matic", dcdm.string()));
	}
	return info;
}


vector<boost::filesystem::path>
dcdm_reel_directories(boost::filesystem::path dcdm)
{
	vector<boost::filesystem::path> reels;
	for (int i = 1; ; ++i) {
		auto const dir = dcdm / fmt::format("reel_{:02d}", i);
		if (!dcp::filesystem::is_directory(dir)) {
			break;
		}
		reels.push_back(dir);
	}
	if (reels.empty()) {
		reels.push_back(dcdm);
	}
	return reels;
}


bool
dcdm_is_picture(boost::filesystem::path path)
{
	return (path.extension() == ".j2c" || path.extension() == ".dpx") && !boost::starts_with(path.filename().string(), ".");
}


string
dcdm_read_file(boost::filesystem::path path)
{
	dcp::ArrayData const data(path);
	return string(reinterpret_cast<char const*>(data.data()), data.size());
}


void
dcdm_write_file(boost::filesystem::path path, string const& contents)
{
	dcp::File file(path, "wb");
	if (!file) {
		throw OpenFileError(path, file.open_error(), OpenFileError::WRITE);
	}
	file.checked_write(contents.data(), contents.size());
	file.close();
}


static
bool
same_bytes(boost::filesystem::path const& a, boost::filesystem::path const& b)
{
	if (dcp::filesystem::file_size(a) != dcp::filesystem::file_size(b)) {
		return false;
	}

	/* A file that cannot be read must not pass for the same (this throws): the caller may delete the other */
	auto x = open_to_read(a);
	auto y = open_to_read(b);
	vector<uint8_t> p(1 << 20), q(1 << 20);
	while (true) {
		auto const n = read_some(x, a, p.data(), p.size());
		if (n != read_some(y, b, q.data(), q.size()) || memcmp(p.data(), q.data(), n) != 0) {
			return false;
		}
		if (n == 0) {
			return true;
		}
	}
}


boost::optional<size_t>
dcdm_wav_data_offset(boost::filesystem::path path)
{
	dcp::File file(path, "rb");
	if (!file) {
		return boost::none;
	}

	uint8_t riff[12];
	if (file.read(riff, 1, 12) != 12 || memcmp(riff, "RIFF", 4) || memcmp(riff + 8, "WAVE", 4)) {
		return boost::none;
	}
	size_t offset = 12;
	while (true) {
		uint8_t chunk[8];
		if (file.read(chunk, 1, 8) != 8) {
			return boost::none;
		}
		uint32_t const size = chunk[4] | (chunk[5] << 8) | (chunk[6] << 16) | (static_cast<uint32_t>(chunk[7]) << 24);
		offset += 8;
		if (!memcmp(chunk, "data", 4)) {
			return offset;
		}
		/* Chunks are padded to an even length */
		auto const skip = static_cast<size_t>(size) + (size & 1);
		file.seek(skip, SEEK_CUR);
		offset += skip;
	}
}


bool
dcdm_same_sound(boost::filesystem::path a, boost::filesystem::path b)
{
	auto const offset_a = dcdm_wav_data_offset(a);
	auto const offset_b = dcdm_wav_data_offset(b);
	if (!offset_a || !offset_b) {
		return false;
	}
	auto const size_a = dcp::filesystem::file_size(a) - *offset_a;
	if (size_a != dcp::filesystem::file_size(b) - *offset_b) {
		return false;
	}

	auto x = open_to_read(a);
	auto y = open_to_read(b);
	vector<uint8_t> p(3 << 20), q(3 << 20);

	/* The same format: the fmt chunk is the first, at 12 (it holds the sample rate); the bext chunk's date is not compared */
	read_some(x, a, p.data(), 36);
	read_some(y, b, q.data(), 36);
	if (memcmp(p.data() + 12, q.data() + 12, 24) != 0) {
		return false;
	}

	x.seek(*offset_a, SEEK_SET);
	y.seek(*offset_b, SEEK_SET);
	while (true) {
		auto const n = read_some(x, a, p.data(), p.size());
		if (n != read_some(y, b, q.data(), q.size())) {
			return false;
		}
		if (n == 0) {
			return true;
		}
		if (memcmp(p.data(), q.data(), n) == 0) {
			continue;
		}
		for (size_t i = 0; i + 2 < n; i += 3) {
			auto sample = [](uint8_t const* s) {
				int32_t v = int32_t(s[0]) | (int32_t(s[1]) << 8) | (int32_t(s[2]) << 16);
				return (v & 0x800000) ? v - 0x1000000 : v;
			};
			if (std::abs(sample(&p[i]) - sample(&q[i])) > 1) {
				return false;
			}
		}
	}
}


bool
dcdm_same_atmos(boost::filesystem::path a, boost::filesystem::path b)
{
	dcp::AtmosAsset x(a);
	dcp::AtmosAsset y(b);
	if (x.intrinsic_duration() != y.intrinsic_duration()) {
		return false;
	}
	auto xr = x.start_read();
	auto yr = y.start_read();
	for (int64_t i = 0; i < x.intrinsic_duration(); ++i) {
		auto f = xr->get_frame(i);
		auto g = yr->get_frame(i);
		if (f->size() != g->size() || memcmp(f->data(), g->data(), f->size()) != 0) {
			return false;
		}
	}
	return true;
}


bool
dcdm_same_text(boost::filesystem::path a, boost::filesystem::path b)
{
	/* The asset ID, the issue date and the subtitle ID are new every time a text asset is written */
	auto strip = [](string s) {
		return boost::regex_replace(s, boost::regex("<(Id|IssueDate|SubtitleID)>[^<]*</\\1>"), string());
	};
	return strip(dcdm_read_file(a)) == strip(dcdm_read_file(b));
}


/** Picture files of a reel, relative to it */
static
vector<boost::filesystem::path>
picture_files(boost::filesystem::path reel)
{
	vector<boost::filesystem::path> out;
	for (auto const& i: dcp::filesystem::recursive_directory_iterator(reel)) {
		if (dcp::filesystem::is_regular_file(i.path()) && dcdm_is_picture(i.path())) {
			out.push_back(i.path().lexically_relative(reel));
		}
	}
	std::sort(out.begin(), out.end());
	return out;
}


static
void
make_read_only(boost::filesystem::path const& path)
{
	boost::filesystem::permissions(dcp::filesystem::fix_long_path(path), boost::filesystem::owner_read | boost::filesystem::group_read | boost::filesystem::others_read);
}


/** Make @param path writable so that Windows will replace or delete it.  Errors are ignored, as whatever is then done
 *  with the file gives its own.
 */
static
void
make_writable(boost::filesystem::path const& path)
{
	boost::system::error_code ec;
	boost::filesystem::permissions(
		dcp::filesystem::fix_long_path(path),
		boost::filesystem::owner_read | boost::filesystem::owner_write | boost::filesystem::group_read | boost::filesystem::others_read,
		ec
		);
}


int
dcdm_link_identical_pictures(boost::filesystem::path dcdm, boost::filesystem::path other)
{
	dcdm = dcdm_canonical_path(dcdm);
	other = dcdm_canonical_path(other);

	auto const a = dcdm_reel_directories(dcdm);
	auto const b = dcdm_reel_directories(other);
	if (a.size() != b.size()) {
		throw std::runtime_error("The two DCDMs have a different number of reels");
	}

	int shared = 0;
	for (size_t reel = 0; reel < a.size(); ++reel) {
		for (auto const& file: picture_files(b[reel])) {
			auto const mine = a[reel] / file;
			auto const theirs = b[reel] / file;
			if (!dcp::filesystem::exists(mine)) {
				continue;
			}
			if (dcp::filesystem::exists(theirs) && boost::filesystem::equivalent(dcp::filesystem::fix_long_path(mine), dcp::filesystem::fix_long_path(theirs))) {
				++shared;
				continue;
			}
			if (!same_bytes(mine, theirs)) {
				continue;
			}
			auto const temporary = theirs.string() + ".link";
			dcp::filesystem::create_hard_link(mine, temporary);
			/* Windows does not replace a read-only file; one with other links shares its permissions with them */
			if (dcp::filesystem::hard_link_count(theirs) == 1) {
				make_writable(theirs);
			}
			dcp::filesystem::rename(temporary, theirs);
			++shared;
		}
	}
	return shared;
}


namespace {

/** One file of a version: what it is and where it will be found */
struct Use
{
	string what;
	/** The version's own file */
	boost::filesystem::path from;
	/** The file to take for the version, in the DCDM or in the auxiliary folder */
	boost::filesystem::path to;
	/** true if @ref to does not exist yet and is to be a copy of @ref from */
	bool store;
};

}


boost::filesystem::path
dcdm_canonical_path(boost::filesystem::path const& path)
{
	/* weakly_canonical() leaves a relative path that does not exist relative; libdcp's does not resolve links */
	auto const canonical = dcp::filesystem::unfix_long_path(boost::filesystem::weakly_canonical(dcp::filesystem::fix_long_path(dcp::filesystem::absolute(path))));
	return canonical.filename().empty() || canonical.filename() == "." ? canonical.parent_path() : canonical;
}


/** @return true if @param path, which need not exist, is @param folder or something inside it.  This asks the disk
 *  and does not compare names, as one folder can have several (Film and film on most Macs).
 */
static
bool
is_within(boost::filesystem::path path, boost::filesystem::path const& folder)
{
	while (true) {
		if (dcp::filesystem::exists(path) && boost::filesystem::equivalent(dcp::filesystem::fix_long_path(path), dcp::filesystem::fix_long_path(folder))) {
			return true;
		}
		auto const parent = path.parent_path();
		if (parent.empty() || parent == path) {
			return false;
		}
		path = parent;
	}
}


static
bool
same_file(boost::filesystem::path const& a, boost::filesystem::path const& b)
{
	if (a.extension() == ".wav") {
		return dcdm_same_sound(a, b);
	} else if (a.extension() == ".mxf") {
		return dcdm_same_atmos(a, b);
	} else if (a.extension() == ".xml") {
		return dcdm_same_text(a, b);
	}
	return same_bytes(a, b);
}


/** @return every file of one reel of a version, each either found in the DCDM's reel or in what earlier versions
 *  stored for that reel, or to be stored in @param stored.  Nothing is written.
 */
static
vector<Use>
plan_reel(boost::filesystem::path const& dcdm_reel, boost::filesystem::path const& version_reel, boost::filesystem::path const& stored, string const& name)
{
	vector<Use> uses;

	/* @param kind start of the names of the files or folders that hold this kind of file in the auxiliary folder
	 * @param in_dcdm the file's path in a DCDM's reel
	 * @param to where to store it if it is new
	 */
	auto add = [&](string const& what, string const& kind, boost::filesystem::path const& in_dcdm, boost::filesystem::path const& to) {
		auto const from = version_reel / in_dcdm;
		vector<boost::filesystem::path> candidates = { dcdm_reel / in_dcdm };
		if (dcp::filesystem::is_directory(stored)) {
			for (auto const& i: dcp::filesystem::directory_iterator(stored)) {
				if (boost::starts_with(i.path().filename().string(), kind + "-")) {
					candidates.push_back(dcp::filesystem::is_directory(i.path()) ? i.path() / in_dcdm.filename() : i.path());
				}
			}
		}
		for (auto const& candidate: candidates) {
			if (dcp::filesystem::exists(candidate) && same_file(candidate, from)) {
				uses.push_back({what, from, candidate, false});
				return;
			}
		}
		uses.push_back({what, from, to, true});
	};

	for (string kind: { "audio", "subtitles", "captions" }) {
		if (!dcp::filesystem::is_directory(version_reel / kind)) {
			continue;
		}
		vector<boost::filesystem::path> files;
		for (auto const& i: dcp::filesystem::directory_iterator(version_reel / kind)) {
			if (dcp::filesystem::is_regular_file(i.path()) && !boost::starts_with(i.path().filename().string(), ".")) {
				files.push_back(i.path().filename());
			}
		}
		std::sort(files.begin(), files.end());
		for (auto const& file: files) {
			add((kind == "audio" ? "sound" : kind) + " " + file.string(), kind, boost::filesystem::path(kind) / file, stored / (kind + "-" + name) / file);
		}
	}

	if (dcp::filesystem::exists(version_reel / "atmos.mxf")) {
		add("Atmos", "atmos", "atmos.mxf", stored / ("atmos-" + name + ".mxf"));
	}

	return uses;
}


/** Write @param text as the auxiliary folder's index; the old index stays until the new one is complete */
static
void
write_index(boost::filesystem::path const& auxiliary, string const& text)
{
	auto const info = auxiliary / auxiliary_info_file;
	auto const temporary = auxiliary / (auxiliary_info_file + ".tmp");
	/* One that was left behind is read-only */
	boost::system::error_code ec;
	dcp::filesystem::remove(temporary, ec);
	dcdm_write_file(temporary, text);
	make_read_only(temporary);
	if (dcp::filesystem::exists(info)) {
		/* Windows does not replace a read-only file */
		make_writable(info);
	}
	/* Nothing may fail after this: the new index is in place */
	dcp::filesystem::rename(temporary, info);
}


static
void
check_version_name(string const& name)
{
	auto const bad = [](char c) {
		return c == '/' || c == '\\' || static_cast<unsigned char>(c) < 0x20;
	};
	if (name.empty() || std::any_of(name.begin(), name.end(), bad)) {
		throw std::runtime_error(fmt::format("`{}' is not a version name", name));
	}
}


/** @return the version's pictures
 *  @throw std::runtime_error if the pictures of any reel are not the same, byte for byte
 */
static
std::set<boost::filesystem::path>
check_same_pictures(vector<boost::filesystem::path> const& dcdm_reels, vector<boost::filesystem::path> const& version_reels)
{
	if (dcdm_reels.size() != version_reels.size()) {
		throw std::runtime_error("The version does not have the DCDM's reels");
	}
	std::set<boost::filesystem::path> checked;
	for (size_t reel = 0; reel < dcdm_reels.size(); ++reel) {
		auto const files = picture_files(version_reels[reel]);
		if (files != picture_files(dcdm_reels[reel])) {
			throw std::runtime_error(fmt::format("Reel {}: the version's pictures are not the DCDM's: it needs a DCDM of its own", reel + 1));
		}
		for (auto const& file: files) {
			if (!same_bytes(dcdm_reels[reel] / file, version_reels[reel] / file)) {
				throw std::runtime_error(fmt::format("Reel {}: {} differs from the DCDM's: it needs a DCDM of its own", reel + 1, file.string()));
			}
			checked.insert(version_reels[reel] / file);
		}
	}
	return checked;
}


/** The version is deleted once it is added, so refuse one with a file that would be lost.
 *  @param known the version's pictures that are the DCDM's too, and its files that are in the plan
 *  @throw std::runtime_error if the version holds anything else than those, DCDM_INFO.txt and hidden files
 */
static
void
check_nothing_unknown(boost::filesystem::path const& version, std::set<boost::filesystem::path> const& known)
{
	for (auto const& i: dcp::filesystem::recursive_directory_iterator(version)) {
		auto const path = i.path();
		if (dcp::filesystem::is_directory(path) || boost::starts_with(path.filename().string(), ".") ||
		    path == version / info_file || known.count(path)) {
			continue;
		}
		throw std::runtime_error(fmt::format("{} is not part of a DCDM and would be deleted with the version: move it first", path.string()));
	}
}


void
dcdm_add_version(boost::filesystem::path dcdm, boost::filesystem::path version, boost::filesystem::path auxiliary, string name)
{
	check_version_name(name);

	/* The index holds paths relative to the auxiliary folder, which need canonical paths to be right */
	dcdm = dcdm_canonical_path(dcdm);
	version = dcdm_canonical_path(version);
	auxiliary = dcdm_canonical_path(auxiliary);
	auto const root = auxiliary / dcdm.filename();
	if (is_within(root, dcdm)) {
		throw std::runtime_error("The auxiliary folder must not be the DCDM, inside it or the folder that holds it");
	}
	/* The version is deleted at the end */
	if (is_within(dcdm, version) || is_within(root, version)) {
		throw std::runtime_error("The version's folder must not be, or hold, the DCDM or the auxiliary folder");
	}

	auto const mine = dcdm_read_info(dcdm);
	auto const theirs = dcdm_read_info(version);
	if (mine.frame_rate != theirs.frame_rate || mine.leader != theirs.leader || mine.size != theirs.size ||
	    mine.reel_frames != theirs.reel_frames || mine.three_d != theirs.three_d) {
		throw std::runtime_error("The version does not have the DCDM's picture size, frame rate, head leader or reels");
	}

	auto const dcdm_reels = dcdm_reel_directories(dcdm);
	auto const version_reels = dcdm_reel_directories(version);
	auto known = check_same_pictures(dcdm_reels, version_reels);

	auto const entry = string("VERSION ") + name + "\n";
	string text;
	if (dcp::filesystem::exists(auxiliary / auxiliary_info_file)) {
		text = dcdm_read_file(auxiliary / auxiliary_info_file);
		if (text.find(entry) != string::npos) {
			throw std::runtime_error(fmt::format("The auxiliary folder already has a version called {}", name));
		}
	} else {
		text =
			"DCDM AUXILIARY FILES\n"
			"====================\n"
			"\n"
			"This folder is not a DCDM.  For the versions that are not a DCDM's own it holds only the files that the DCDMs\n"
			"and the other versions do not already hold.  A version is the picture of one DCDM plus the files listed for\n"
			"it.  Sound that differs by at most 1 LSB in some samples (rounding when the same mix is encoded twice) is\n"
			"the same mix.  Channel 14 of a DCP sound file (the Atmos sync) is not a DCDM channel.\n"
			"\n";
	}

	bool const several_reels = dcdm_reels.size() > 1;
	text += entry;
	text += fmt::format("  Picture: {}{}{}\n", dcdm.filename().string(), several_reels ? "/reel_NN" : "", mine.j2k ? "/picture" : "");
	/* The whole names of the caption tracks are nowhere else */
	for (auto const& track: theirs.tracks) {
		text += fmt::format("  Track: {}\n", track);
	}

	vector<Use> to_store;
	for (size_t reel = 0; reel < dcdm_reels.size(); ++reel) {
		auto const reel_name = fmt::format("reel_{:02d}", reel + 1);
		text += fmt::format("  {}:\n", reel_name);
		for (auto const& use: plan_reel(dcdm_reels[reel], version_reels[reel], several_reels ? root / reel_name : root, name)) {
			auto relative = use.to.lexically_relative(auxiliary);
			/* Another drive on Windows has no relative path */
			text += fmt::format("    {} = {}\n", use.what, (relative.empty() ? use.to : relative).generic_string());
			known.insert(use.from);
			if (use.store) {
				to_store.push_back(use);
			}
		}
	}
	text += "\n";

	check_nothing_unknown(version, known);

	/* Copy, then write the index, and only then delete the version, so that a failure loses nothing */
	vector<boost::filesystem::path> stored;
	try {
		dcp::filesystem::create_directories(auxiliary);
		for (auto const& use: to_store) {
			if (dcp::filesystem::exists(use.to)) {
				throw std::runtime_error(fmt::format("{} already exists but is not the version's", use.to.string()));
			}
			dcp::filesystem::create_directories(use.to.parent_path());
			stored.push_back(use.to);
			dcp::filesystem::copy_file(use.from, use.to);
			make_read_only(use.to);
		}
		write_index(auxiliary, text);
	} catch (...) {
		for (auto const& path: stored) {
			make_writable(path);
			boost::system::error_code ec;
			dcp::filesystem::remove(path, ec);
		}
		throw;
	}

	try {
		for (auto const& i: dcp::filesystem::recursive_directory_iterator(version)) {
			/* A picture that is a hard link shares its permissions with the DCDM's, which must stay as they are */
			if (dcp::filesystem::is_regular_file(i.path()) && dcp::filesystem::hard_link_count(i.path()) == 1) {
				make_writable(i.path());
			}
		}
		dcp::filesystem::remove_all(version);
	} catch (std::exception& e) {
		throw std::runtime_error(fmt::format("Version {} was added, but {} could not be deleted: {}", name, version.string(), e.what()));
	}
}
