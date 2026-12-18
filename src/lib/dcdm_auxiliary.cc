/*
    Copyright (C) 2026 Jaume Puig <james.puig@elcine.com>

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
#include <dcp/atmos_asset.h>
#include <dcp/atmos_asset_reader.h>
#include <dcp/atmos_frame.h>
#include <dcp/filesystem.h>
#include <fmt/format.h>
#include <boost/algorithm/string.hpp>
#include <boost/filesystem/fstream.hpp>
#include <boost/regex.hpp>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <set>
#include <stdexcept>


using std::string;
using std::vector;
namespace fs = boost::filesystem;


static string const info_file = "DCDM_INFO.txt";
static string const auxiliary_info_file = "AUXILIAR_INFO.txt";


static
string
read_text(fs::path const& path)
{
	fs::ifstream in(path, std::ios::binary);
	if (!in) {
		throw std::runtime_error(fmt::format("Could not open {}", path.string()));
	}
	return string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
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
dcdm_read_info(fs::path dcdm)
{
	auto const path = dcdm / info_file;
	if (!dcp::filesystem::exists(path)) {
		throw std::runtime_error(fmt::format("{} has no {}", dcdm.string(), info_file));
	}

	DCDMInfo info;
	vector<string> lines;
	boost::split(lines, read_text(path), boost::is_any_of("\n"));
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
		if (after(line, "Title:", value)) {
			info.title = value;
		} else if (after(line, "Format:", value)) {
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
		} else if (after(line, "Text format:", value)) {
			info.interop = boost::starts_with(value, "Interop");
		}
	}

	if (info.frame_rate == 0 || info.reel_frames.empty() || info.channels.empty()) {
		throw std::runtime_error(fmt::format("{} is not a DCDM written by DCP-o-matic", dcdm.string()));
	}
	return info;
}


vector<fs::path>
dcdm_reel_directories(fs::path dcdm)
{
	vector<fs::path> reels;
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


static
bool
same_bytes(fs::path const& a, fs::path const& b)
{
	if (dcp::filesystem::file_size(a) != dcp::filesystem::file_size(b)) {
		return false;
	}
	fs::ifstream x(a, std::ios::binary);
	fs::ifstream y(b, std::ios::binary);
	vector<char> p(1 << 20), q(1 << 20);
	while (x) {
		x.read(p.data(), p.size());
		y.read(q.data(), q.size());
		if (x.gcount() != y.gcount() || memcmp(p.data(), q.data(), x.gcount()) != 0) {
			return false;
		}
	}
	return true;
}


boost::optional<size_t>
dcdm_wav_data_offset(fs::path path)
{
	fs::ifstream in(path, std::ios::binary);
	uint8_t riff[12];
	in.read(reinterpret_cast<char*>(riff), 12);
	if (in.gcount() != 12 || memcmp(riff, "RIFF", 4) || memcmp(riff + 8, "WAVE", 4)) {
		return boost::none;
	}
	size_t offset = 12;
	while (true) {
		uint8_t chunk[8];
		in.read(reinterpret_cast<char*>(chunk), 8);
		if (in.gcount() != 8) {
			return boost::none;
		}
		uint32_t const size = chunk[4] | (chunk[5] << 8) | (chunk[6] << 16) | (static_cast<uint32_t>(chunk[7]) << 24);
		offset += 8;
		if (!memcmp(chunk, "data", 4)) {
			return offset;
		}
		/* Chunks are padded to an even length */
		auto const skip = static_cast<size_t>(size) + (size & 1);
		in.seekg(static_cast<std::streamoff>(skip), std::ios::cur);
		offset += skip;
	}
}


bool
dcdm_same_sound(fs::path a, fs::path b)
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

	fs::ifstream x(a, std::ios::binary);
	fs::ifstream y(b, std::ios::binary);
	vector<uint8_t> p(3 << 20), q(3 << 20);

	/* The same format: the fmt chunk is the first, at 12 (it holds the sample rate); the bext chunk's date is not compared */
	x.read(reinterpret_cast<char*>(p.data()), 36);
	y.read(reinterpret_cast<char*>(q.data()), 36);
	if (memcmp(p.data() + 12, q.data() + 12, 24) != 0) {
		return false;
	}

	x.seekg(*offset_a);
	y.seekg(*offset_b);
	while (x && y) {
		x.read(reinterpret_cast<char*>(p.data()), p.size());
		y.read(reinterpret_cast<char*>(q.data()), q.size());
		auto const n = static_cast<size_t>(x.gcount());
		if (n != static_cast<size_t>(y.gcount())) {
			return false;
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
	return true;
}


bool
dcdm_same_atmos(fs::path a, fs::path b)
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
dcdm_same_text(fs::path a, fs::path b)
{
	/* The asset ID, the issue date and the subtitle ID are new every time a text asset is written */
	auto strip = [](string s) {
		return boost::regex_replace(s, boost::regex("<(Id|IssueDate|SubtitleID)>[^<]*</\\1>"), string());
	};
	return strip(read_text(a)) == strip(read_text(b));
}


/** Picture files of a reel (relative to it): everything that is not sound, Atmos or text */
static
vector<fs::path>
picture_files(fs::path reel)
{
	static std::set<string> const other = { "audio", "subtitles", "captions", "atmos.mxf", "DCDM_INFO.txt", "DCDM_INCOMPLETE.txt" };
	vector<fs::path> out;
	for (auto i = fs::recursive_directory_iterator(reel); i != fs::recursive_directory_iterator(); ++i) {
		auto const relative = i->path().lexically_relative(reel);
		if (other.count(relative.begin()->string())) {
			if (fs::is_directory(i->path())) {
				i.disable_recursion_pending();
			}
			continue;
		}
		if (fs::is_regular_file(i->path()) && !boost::starts_with(i->path().filename().string(), ".")) {
			out.push_back(relative);
		}
	}
	std::sort(out.begin(), out.end());
	return out;
}


static
bool
is_xml(fs::path const& path)
{
	return path.extension() == ".xml";
}


static
void
make_read_only(fs::path const& path)
{
	fs::permissions(path, fs::owner_read | fs::group_read | fs::others_read);
}


int
dcdm_link_identical_pictures(fs::path dcdm, fs::path other)
{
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
			if (dcp::filesystem::exists(theirs) && fs::equivalent(mine, theirs)) {
				++shared;
				continue;
			}
			if (!same_bytes(mine, theirs)) {
				continue;
			}
			auto const temporary = theirs.string() + ".link";
			dcp::filesystem::create_hard_link(mine, temporary);
			fs::permissions(theirs, fs::owner_read | fs::owner_write | fs::group_read | fs::others_read);
			fs::rename(temporary, theirs);
			++shared;
		}
	}
	return shared;
}


namespace {

/** Where a version's file is taken from, as a path relative to the auxiliary folder */
struct Use
{
	string what;
	string where;
};

}


/** @return a file of the same kind already stored for this picture (in the DCDM or the auxiliary folder) that
 *  @param same accepts, or an empty path
 */
static
fs::path
find_existing(vector<fs::path> const& candidates, fs::path const& file, std::function<bool (fs::path const&, fs::path const&)> same)
{
	for (auto const& candidate: candidates) {
		if (dcp::filesystem::exists(candidate) && same(candidate, file)) {
			return candidate;
		}
	}
	return {};
}


void
dcdm_add_version(fs::path dcdm, fs::path version, fs::path auxiliary, string name)
{
	if (name.empty() || name.find_first_of("/\\") != string::npos) {
		throw std::runtime_error(fmt::format("`{}' is not a version name", name));
	}

	auto const mine = dcdm_read_info(dcdm);
	auto const theirs = dcdm_read_info(version);
	if (mine.frame_rate != theirs.frame_rate || mine.leader != theirs.leader || mine.size.width != theirs.size.width ||
	    mine.size.height != theirs.size.height || mine.reel_frames != theirs.reel_frames || mine.three_d != theirs.three_d) {
		throw std::runtime_error("The version does not have the DCDM's picture size, frame rate, head leader or reels");
	}

	auto const mine_reels = dcdm_reel_directories(dcdm);
	auto const their_reels = dcdm_reel_directories(version);
	for (size_t reel = 0; reel < mine_reels.size(); ++reel) {
		auto const files = picture_files(their_reels[reel]);
		if (files != picture_files(mine_reels[reel])) {
			throw std::runtime_error(fmt::format("Reel {}: the version's pictures are not the DCDM's: it needs a DCDM of its own", reel + 1));
		}
		for (auto const& file: files) {
			if (!same_bytes(mine_reels[reel] / file, their_reels[reel] / file)) {
				throw std::runtime_error(fmt::format("Reel {}: {} differs from the DCDM's: it needs a DCDM of its own", reel + 1, file.string()));
			}
		}
	}

	auto const root = auxiliary / dcdm.filename();
	auto const entry = string("VERSION ") + name;
	if (dcp::filesystem::exists(auxiliary / auxiliary_info_file) && read_text(auxiliary / auxiliary_info_file).find(entry + "\n") != string::npos) {
		throw std::runtime_error(fmt::format("The auxiliary folder already has a version called {}", name));
	}

	string text;
	if (!dcp::filesystem::exists(auxiliary / auxiliary_info_file)) {
		text =
			"DCDM AUXILIARY FILES\n"
			"====================\n"
			"\n"
			"This folder is not a DCDM.  For the versions that are not a DCDM's own it holds only the files that the DCDMs\n"
			"and the other versions do not already hold, byte for byte.  A version is the picture of one DCDM plus the\n"
			"files listed for it.  Sound that differs by at most 1 LSB in some samples (rounding when the same mix is\n"
			"encoded twice) is the same mix.  Channel 14 of a DCP sound file (the Atmos sync) is not a DCDM channel.\n"
			"\n";
	} else {
		text = read_text(auxiliary / auxiliary_info_file);
	}
	text += fmt::format("{}\n  Picture: {}\n", entry, (dcdm.filename().string()) + "/reel_NN/picture");

	auto relative = [&](fs::path const& p) {
		return p.lexically_relative(auxiliary).generic_string();
	};

	for (size_t reel = 0; reel < mine_reels.size(); ++reel) {
		auto const reel_name = mine_reels.size() > 1 ? fmt::format("reel_{:02d}", reel + 1) : string("reel_01");
		auto const stored = mine_reels.size() > 1 ? root / reel_name : root;

		/* What each kind of file can be compared with: the DCDM's and what earlier versions stored */
		auto earlier = [&](string const& pattern_prefix, string const& file) {
			vector<fs::path> out = { mine_reels[reel] / file };
			if (dcp::filesystem::is_directory(stored)) {
				for (auto const& i: fs::directory_iterator(stored)) {
					if (boost::starts_with(i.path().filename().string(), pattern_prefix)) {
						auto const candidate = fs::is_directory(i.path()) ? i.path() / fs::path(file).filename() : i.path();
						out.push_back(candidate);
					}
				}
			}
			return out;
		};

		auto keep = [&](fs::path const& from, fs::path const& to) {
			dcp::filesystem::create_directories(to.parent_path());
			fs::rename(from, to);
			make_read_only(to);
		};

		vector<Use> uses;

		if (dcp::filesystem::is_directory(their_reels[reel] / "audio")) {
			for (auto const& wav: fs::directory_iterator(their_reels[reel] / "audio")) {
				auto const label = wav.path().filename();
				auto const known = find_existing(earlier("audio-", (fs::path("audio") / label).string()), wav.path(), dcdm_same_sound);
				if (!known.empty()) {
					uses.push_back({ "sound " + label.string(), relative(known) });
				} else {
					auto const to = stored / ("audio-" + name) / label;
					keep(wav.path(), to);
					uses.push_back({ "sound " + label.string(), relative(to) });
				}
			}
		}

		if (dcp::filesystem::exists(their_reels[reel] / "atmos.mxf")) {
			auto const file = their_reels[reel] / "atmos.mxf";
			auto const known = find_existing(earlier("atmos-", "atmos.mxf"), file, dcdm_same_atmos);
			if (!known.empty()) {
				uses.push_back({ "Atmos", relative(known) });
			} else {
				auto const to = stored / ("atmos-" + name + ".mxf");
				keep(file, to);
				uses.push_back({ "Atmos", relative(to) });
			}
		}

		for (string kind: { "subtitles", "captions" }) {
			if (!dcp::filesystem::is_directory(their_reels[reel] / kind)) {
				continue;
			}
			for (auto const& i: fs::directory_iterator(their_reels[reel] / kind)) {
				auto const file = i.path().filename();
				auto const in_dcdm = (fs::path(kind) / file).string();
				auto same = [](fs::path const& a, fs::path const& b) {
					return is_xml(a) ? dcdm_same_text(a, b) : same_bytes(a, b);
				};
				auto const known = find_existing(earlier(kind + "-", in_dcdm), i.path(), same);
				if (!known.empty()) {
					uses.push_back({ kind + " " + file.string(), relative(known) });
				} else {
					auto const to = stored / (kind + "-" + name) / file;
					keep(i.path(), to);
					uses.push_back({ kind + " " + file.string(), relative(to) });
				}
			}
		}

		text += fmt::format("  {}:\n", reel_name);
		for (auto const& use: uses) {
			text += fmt::format("    {} = {}\n", use.what, use.where);
		}
	}
	text += "\n";

	dcp::filesystem::create_directories(auxiliary);
	auto const info = auxiliary / auxiliary_info_file;
	if (dcp::filesystem::exists(info)) {
		fs::permissions(info, fs::owner_read | fs::owner_write | fs::group_read | fs::others_read);
	}
	{
		fs::ofstream out(info, std::ios::binary | std::ios::trunc);
		out << text;
	}
	make_read_only(info);

	/* Nothing the version holds is kept except what was moved above */
	for (auto i = fs::recursive_directory_iterator(version); i != fs::recursive_directory_iterator(); ++i) {
		if (fs::is_regular_file(i->path())) {
			fs::permissions(i->path(), fs::owner_read | fs::owner_write);
		}
	}
	fs::remove_all(version);
}
