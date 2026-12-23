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
#include "dcdm_j2k_writer.h"
#include "dcdm_leader.h"
#include "dcdm_verify.h"
#include "wav_writer.h"
#include <dcp/atmos_asset.h>
#include <dcp/filesystem.h>
#include <fmt/format.h>
#include <libxml++/libxml++.h>
#include <nettle/sha2.h>
#include <boost/algorithm/string.hpp>
#include <boost/filesystem/fstream.hpp>
#include <boost/regex.hpp>
#include <boost/thread.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <sys/stat.h>


using std::map;
using std::string;
using std::vector;
namespace fs = boost::filesystem;


namespace {

/** Problems found by the checks, which run on several threads */
class Problems
{
public:
	void add(string const& s) {
		std::lock_guard<std::mutex> lm(_mutex);
		_all.push_back(s);
	}

	vector<string> take() {
		std::sort(_all.begin(), _all.end());
		return _all;
	}

	/** Set to make the checks end early, when nobody wants their result */
	std::atomic<bool> stop{false};

private:
	std::mutex _mutex;
	vector<string> _all;
};

}


static
vector<uint8_t>
read_file(fs::path const& path)
{
	fs::ifstream in(path, std::ios::binary);
	return vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}


/** Read only the first @param n bytes of @param path */
static
vector<uint8_t>
read_head(fs::path const& path, size_t n)
{
	fs::ifstream in(path, std::ios::binary);
	vector<uint8_t> d(n);
	in.read(reinterpret_cast<char*>(d.data()), n);
	d.resize(static_cast<size_t>(in.gcount()));
	return d;
}


static
uint32_t
be(vector<uint8_t> const& d, size_t o, int bytes)
{
	uint32_t v = 0;
	for (int i = 0; i < bytes; ++i) {
		v = (v << 8) | d[o + i];
	}
	return v;
}


static
uint32_t
le(vector<uint8_t> const& d, size_t o, int bytes)
{
	uint32_t v = 0;
	for (int i = bytes - 1; i >= 0; --i) {
		v = (v << 8) | d[o + i];
	}
	return v;
}


/** @return what is wrong with the main header of one JPEG 2000 codestream, or an empty string */
static
string
j2k_problem(fs::path const& path, DCDMInfo const& info)
{
	auto const d = read_head(path, 2048);
	if (d.size() < 4 || be(d, 0, 2) != 0xff4f) {
		return "not a JPEG 2000 codestream (no SOC)";
	}
	{
		fs::ifstream in(path, std::ios::binary);
		in.seekg(-2, std::ios::end);
		vector<uint8_t> end(2);
		in.read(reinterpret_cast<char*>(end.data()), 2);
		if (be(end, 0, 2) != 0xffd9) {
			return "cut short (no EOC at the end)";
		}
	}

	bool siz = false, cod = false, tlm = false;
	size_t o = 2;
	while (o + 4 <= d.size()) {
		auto const marker = be(d, o, 2);
		if (marker == 0xff90) {
			break;
		}
		auto const length = be(d, o + 2, 2);
		if (o + 2 + length > d.size()) {
			return "main header too long";
		}
		if (marker == 0xff51) {
			siz = true;
			/* 38 bytes and 3 for each of 3 components */
			if (length < 47) {
				return "SIZ too short";
			}
			if (be(d, o + 4, 2) != dcdm_j2k_rsiz(info.size, info.frame_rate)) {
				return fmt::format("Rsiz is {:#x}, not the IMF reversible profile {:#x}", be(d, o + 4, 2), dcdm_j2k_rsiz(info.size, info.frame_rate));
			}
			if (be(d, o + 6, 4) != static_cast<uint32_t>(info.size.width) || be(d, o + 10, 4) != static_cast<uint32_t>(info.size.height)) {
				return fmt::format("size is {}x{}, not {}x{}", be(d, o + 6, 4), be(d, o + 10, 4), info.size.width, info.size.height);
			}
			if (be(d, o + 38, 2) != 3) {
				return "not 3 components";
			}
			for (int c = 0; c < 3; ++c) {
				if (d[o + 40 + c * 3] != 11) {
					return "components are not 12-bit unsigned";
				}
			}
		} else if (marker == 0xff52) {
			cod = true;
			if (length < 12) {
				return "COD too short";
			}
			if (d[o + 5] != 4) {
				return "progression is not CPRL";
			}
			if (d[o + 10] != 3 || d[o + 11] != 3) {
				return "code-blocks are not 32x32";
			}
			if (d[o + 13] != 1) {
				return "wavelet is not the reversible 5/3";
			}
		} else if (marker == 0xff55) {
			tlm = true;
		}
		o += 2 + length;
	}

	if (!siz || !cod) {
		return "no SIZ or COD";
	}
	if (!tlm) {
		return "no TLM marker";
	}
	return {};
}


/** @return what is wrong with the header or the length of a DPX file, or an empty string */
static
string
dpx_problem(fs::path const& path)
{
	auto const head = read_head(path, 20);
	if (head.size() < 20 || memcmp(head.data(), "SDPX", 4) != 0) {
		return "not a DPX file";
	}
	if (be(head, 16, 4) != dcp::filesystem::file_size(path)) {
		return "not as long as its header says";
	}
	return {};
}


static
void
check_pictures(fs::path reel, int reel_number, DCDMInfo const& info, Problems& problems, std::vector<std::future<void>>& jobs, int& files)
{
	auto const where = fmt::format("reel {}", reel_number);
	auto const total = info.leader + info.reel_frames[reel_number - 1];
	vector<fs::path> sequences;
	if (info.three_d) {
		sequences = { info.j2k ? reel / "picture" / "left" : reel / "left", info.j2k ? reel / "picture" / "right" : reel / "right" };
	} else {
		sequences = { info.j2k ? reel / "picture" : reel };
	}

	for (auto const& sequence: sequences) {
		if (!dcp::filesystem::is_directory(sequence)) {
			problems.add(fmt::format("{}: no {}", where, sequence.string()));
			continue;
		}

		/* A reel's DPX pictures are beside its other files */
		std::set<string> names;
		for (auto const& i: fs::directory_iterator(sequence)) {
			if (fs::is_regular_file(i.path()) && dcdm_is_picture(i.path())) {
				names.insert(i.path().filename().string());
			}
		}
		/* Contiguous 8-digit names from 0 (SMPTE ST 428-24) */
		auto name = [&](int i) {
			return info.j2k ? fmt::format("{:08d}.pdc.j2c", i) : fmt::format("frame_{:08d}.dpx", i);
		};
		if (static_cast<int>(names.size()) != total) {
			problems.add(fmt::format("{}: {} has {} pictures, not {} (leader {} + action {})", where, sequence.string(), names.size(), total, info.leader, info.reel_frames[reel_number - 1]));
		}
		for (int i = 0; i < total; ++i) {
			if (!names.count(name(i))) {
				problems.add(fmt::format("{}: {} is missing", where, (sequence / name(i)).string()));
				break;
			}
		}

		files += static_cast<int>(names.size());
		/* One task per slice of the sequence */
		auto const tasks = std::max(1U, boost::thread::hardware_concurrency());
		for (unsigned t = 0; t < tasks; ++t) {
			jobs.push_back(std::async(std::launch::async, [=, &problems, &info]() {
				for (int i = static_cast<int>(t); i < total && !problems.stop; i += static_cast<int>(tasks)) {
					auto const file = sequence / name(i);
					if (!dcp::filesystem::exists(file)) {
						continue;
					}
					auto const problem = info.j2k ? j2k_problem(file, info) : dpx_problem(file);
					if (!problem.empty()) {
						problems.add(fmt::format("{}: {}: {}", where, file.string(), problem));
					}
				}
			}));
		}
	}
}


static
void
check_sound(fs::path reel, int reel_number, DCDMInfo const& info, Problems& problems, std::vector<std::future<void>>& jobs, int& files)
{
	auto const where = fmt::format("reel {}", reel_number);
	auto const rate = info.frame_rate;
	auto const samples_per_frame = info.sample_rate / rate;
	auto const frames = info.reel_frames[reel_number - 1];
	auto const head = dcdm_leader_audio(rate, info.sample_rate);
	auto const tail = dcdm_tail_audio(rate, info.sample_rate);
	size_t const expected_samples_bytes = 3 * (head.size() + static_cast<size_t>(samples_per_frame) * frames + tail.size());

	for (auto const& label: info.channels) {
		auto const path = reel / "audio" / (label + ".wav");
		++files;
		if (!dcp::filesystem::exists(path)) {
			problems.add(fmt::format("{}: {} is missing", where, path.string()));
			continue;
		}
		jobs.push_back(std::async(std::launch::async, [=, &problems]() {
			auto const size = dcp::filesystem::file_size(path);
			auto const offset = dcdm_wav_data_offset(path);
			if (!offset || size != *offset + expected_samples_bytes) {
				problems.add(fmt::format("{}: {} has {} bytes of sound, not {} (leader + {} frames + tail)", where, path.string(), offset ? size - *offset : size, expected_samples_bytes, frames));
				return;
			}
			/* fmt chunk first (PCM, mono, rate, 24 bits); a bext chunk, if any, is whole; the data size is the file's */
			auto const d = read_head(path, *offset);
			bool const bext = d.size() >= 44 && !memcmp(d.data() + 36, "bext", 4);
			if (d.size() < 44 || memcmp(d.data(), "RIFF", 4) || memcmp(d.data() + 8, "WAVEfmt ", 8) || le(d, 20, 2) != 1 || le(d, 22, 2) != 1 ||
			    le(d, 24, 4) != static_cast<uint32_t>(info.sample_rate) || le(d, 34, 2) != 24 ||
			    (bext && le(d, 40, 4) < 602) || le(d, *offset - 4, 4) != size - *offset || le(d, 4, 4) != size - 8) {
				problems.add(fmt::format("{}: {} is not 24-bit linear PCM mono at {} Hz", where, path.string(), info.sample_rate));
				return;
			}

			/* The leader and the tail are exactly the two-pop and tail pop of RP 428-4 5.2.4 */
			auto check = [&](size_t first_sample, vector<float> const& want, string const& what) {
				fs::ifstream in(path, std::ios::binary);
				in.seekg(static_cast<std::streamoff>(*offset + 3 * first_sample));
				vector<uint8_t> got(3 * want.size());
				in.read(reinterpret_cast<char*>(got.data()), got.size());
				for (size_t i = 0; i < want.size(); ++i) {
					int32_t v = static_cast<int32_t>(le(got, 3 * i, 3));
					if (((v & 0x800000) ? v - 0x1000000 : v) != wav_sample(want[i])) {
						problems.add(fmt::format("{}: {} differs from the {} at sample {}", where, path.string(), what, first_sample + i));
						return;
					}
				}
			};
			check(0, head, "head leader sound (two-pop 2 s before the first frame of action)");
			check(head.size() + static_cast<size_t>(samples_per_frame) * frames, tail, "tail pop (2 s after the start of the last frame of action)");
		}));
	}

	/* Any other WAV in audio/ is not in DCDM_INFO.txt */
	if (dcp::filesystem::is_directory(reel / "audio")) {
		for (auto const& i: fs::directory_iterator(reel / "audio")) {
			auto const stem = i.path().stem().string();
			if (i.path().extension() != ".wav" || std::find(info.channels.begin(), info.channels.end(), stem) == info.channels.end()) {
				problems.add(fmt::format("{}: {} is not a channel of DCDM_INFO.txt", where, i.path().string()));
			}
		}
	}
}


static
void
check_text(fs::path reel, int reel_number, Problems& problems, int& files)
{
	for (string kind: { "subtitles", "captions" }) {
		if (!dcp::filesystem::is_directory(reel / kind)) {
			continue;
		}
		for (auto const& i: fs::directory_iterator(reel / kind)) {
			if (i.path().extension() != ".xml") {
				continue;
			}
			++files;
			auto const where = fmt::format("reel {}: {}", reel_number, i.path().string());
			try {
				xmlpp::DomParser parser;
				parser.parse_file(i.path().string());
			} catch (std::exception& e) {
				problems.add(fmt::format("{}: not well-formed XML: {}", where, e.what()));
				continue;
			}
			auto const bytes = read_file(i.path());
			auto const text = string(bytes.begin(), bytes.end());
			boost::regex const font("<LoadFont[^>]*URI=\"([^\"]+)\"");
			for (auto m = boost::sregex_iterator(text.begin(), text.end(), font); m != boost::sregex_iterator(); ++m) {
				if (!dcp::filesystem::exists(i.path().parent_path() / (*m)[1].str())) {
					problems.add(fmt::format("{}: font {} is not beside it", where, (*m)[1].str()));
				}
			}
		}
	}
}


struct Hash
{
	string digest;
	uintmax_t size = 0;
	/** Why the file could not be read, or empty */
	string error;
};


/** SHA-256 of every file, once for each set of hard links (not on Windows, whose stat() does not identify a file) */
static
map<fs::path, Hash>
hash_files(vector<fs::path> const& paths)
{
	map<fs::path, Hash> out;
	std::mutex mutex;
	std::map<std::pair<dev_t, ino_t>, Hash> done;
	std::atomic<size_t> next{0};

	auto worker = [&]() {
		while (true) {
			auto const index = next++;
			if (index >= paths.size()) {
				return;
			}
			auto const& path = paths[index];
			struct stat st = {};
#ifdef DCPOMATIC_WINDOWS
			bool const linked = false;
#else
			bool const linked = stat(path.string().c_str(), &st) == 0 && st.st_nlink > 1;
#endif
			auto const key = std::make_pair(st.st_dev, st.st_ino);
			if (linked) {
				std::lock_guard<std::mutex> lm(mutex);
				auto i = done.find(key);
				if (i != done.end()) {
					out[path] = i->second;
					continue;
				}
			}

			sha256_ctx ctx;
			sha256_init(&ctx);
			fs::ifstream in(path, std::ios::binary);
			vector<uint8_t> buffer(1 << 22);
			Hash h;
			if (!in) {
				h.error = "cannot be opened";
			}
			while (in) {
				in.read(reinterpret_cast<char*>(buffer.data()), buffer.size());
				if (in.bad()) {
					h.error = "cannot be read";
					break;
				}
				sha256_update(&ctx, static_cast<size_t>(in.gcount()), buffer.data());
				h.size += static_cast<uintmax_t>(in.gcount());
			}
			/* Some libraries take a read error for the end of the file */
			if (h.error.empty() && h.size != dcp::filesystem::file_size(path)) {
				h.error = "cannot be read to its end";
			}
			uint8_t sum[SHA256_DIGEST_SIZE];
			sha256_digest(&ctx, SHA256_DIGEST_SIZE, sum);
			for (auto b: sum) {
				h.digest += fmt::format("{:02x}", b);
			}

			std::lock_guard<std::mutex> lm(mutex);
			out[path] = h;
			if (linked) {
				done[key] = h;
			}
		}
	};

	vector<std::future<void>> threads;
	for (unsigned i = 0; i < std::max(1U, boost::thread::hardware_concurrency()); ++i) {
		threads.push_back(std::async(std::launch::async, worker));
	}
	for (auto& t: threads) {
		t.get();
	}
	return out;
}


/** @return every file under @param root but @param manifest, which can be there too */
static
vector<fs::path>
files_for_manifest(fs::path const& root, fs::path const& manifest)
{
	vector<fs::path> paths;
	bool const exists = dcp::filesystem::exists(manifest);
	for (auto i = fs::recursive_directory_iterator(root); i != fs::recursive_directory_iterator(); ++i) {
		if (fs::is_regular_file(i->path()) && !(exists && fs::equivalent(i->path(), manifest))) {
			paths.push_back(i->path());
		}
	}
	return paths;
}


/** Check the files under @param root against the manifest */
static
void
check_manifest(fs::path root, fs::path manifest, Problems& problems, int& files)
{
	if (!dcp::filesystem::exists(manifest)) {
		problems.add(fmt::format("manifest {} does not exist", manifest.string()));
		return;
	}

	map<string, std::pair<string, uintmax_t>> listed;
	vector<string> lines;
	auto const bytes = read_file(manifest);
	boost::split(lines, string(bytes.begin(), bytes.end()), boost::is_any_of("\n"));
	boost::regex const line_format("^([0-9a-f]{64})  ([0-9]{1,18})  (.+)$");
	for (auto const& line: lines) {
		if (line.empty()) {
			continue;
		}
		boost::smatch m;
		if (!boost::regex_match(line, m, line_format)) {
			problems.add(fmt::format("manifest line not `sha256  size  path': {}", line));
			continue;
		}
		listed[m[3].str()] = { m[1].str(), std::stoull(m[2].str()) };
	}

	vector<fs::path> paths;
	map<fs::path, string> relative;
	for (auto const& path: files_for_manifest(root, manifest)) {
		auto const rel = path.lexically_relative(root).generic_string();
		if (listed.count(rel)) {
			paths.push_back(path);
			relative[path] = rel;
		} else {
			problems.add(fmt::format("{} is not in the manifest", rel));
		}
	}
	for (auto const& i: listed) {
		if (!dcp::filesystem::exists(root / i.first)) {
			problems.add(fmt::format("{} is in the manifest but missing", i.first));
		}
	}

	for (auto const& i: hash_files(paths)) {
		auto const& want = listed[relative[i.first]];
		++files;
		if (!i.second.error.empty()) {
			problems.add(fmt::format("{} {}", relative[i.first], i.second.error));
		} else if (i.second.size != want.second) {
			problems.add(fmt::format("{} is {} bytes, the manifest says {}", relative[i.first], i.second.size, want.second));
		} else if (i.second.digest != want.first) {
			problems.add(fmt::format("{} has another SHA-256 than the manifest's", relative[i.first]));
		}
	}
}


DCDMVerification
dcdm_verify(fs::path dcdm, boost::optional<fs::path> manifest)
{
	Problems problems;
	DCDMVerification result;

	DCDMInfo info;
	try {
		info = dcdm_read_info(dcdm);
	} catch (std::exception& e) {
		result.problems.push_back(e.what());
		return result;
	}

	if (dcp::filesystem::exists(dcdm / "DCDM_INCOMPLETE.txt")) {
		problems.add("DCDM_INCOMPLETE.txt says that the export did not finish");
	}

	auto const reels = dcdm_reel_directories(dcdm);
	if (reels.size() != info.reel_frames.size()) {
		problems.add(fmt::format("DCDM_INFO.txt gives {} reels, the folder has {}", info.reel_frames.size(), reels.size()));
	}

	std::vector<std::future<void>> jobs;
	bool any_atmos = false;
	for (size_t i = 0; i < std::min(reels.size(), info.reel_frames.size()); ++i) {
		int const number = static_cast<int>(i) + 1;
		check_pictures(reels[i], number, info, problems, jobs, result.files_checked);
		check_sound(reels[i], number, info, problems, jobs, result.files_checked);
		check_text(reels[i], number, problems, result.files_checked);

		auto const atmos = reels[i] / "atmos.mxf";
		if (info.atmos_reels.count(number) && !dcp::filesystem::exists(atmos)) {
			problems.add(fmt::format("reel {}: no atmos.mxf, though DCDM_INFO.txt says there is Atmos", number));
		} else if (dcp::filesystem::exists(atmos)) {
			any_atmos = true;
			++result.files_checked;
			try {
				dcp::AtmosAsset asset(atmos);
				auto const want = info.leader + info.reel_frames[i];
				if (asset.intrinsic_duration() != want) {
					problems.add(fmt::format("reel {}: atmos.mxf has {} frames, not {} (leader {} + action {})", number, asset.intrinsic_duration(), want, info.leader, info.reel_frames[i]));
				}
			} catch (std::exception& e) {
				problems.add(fmt::format("reel {}: atmos.mxf cannot be read: {}", number, e.what()));
			}
		}
	}
	/* Older DCDM_INFO.txt files do not say which reels have Atmos */
	if (info.atmos && info.atmos_reels.empty() && !any_atmos) {
		problems.add("no reel has atmos.mxf, though DCDM_INFO.txt says there is Atmos");
	}
	try {
		for (auto& job: jobs) {
			while (job.wait_for(std::chrono::milliseconds(100)) != std::future_status::ready) {
				boost::this_thread::interruption_point();
			}
			job.get();
		}
	} catch (boost::thread_interrupted&) {
		/* A Job was cancelled, and its thread must end soon */
		problems.stop = true;
		throw;
	}

	if (manifest) {
		check_manifest(dcdm, *manifest, problems, result.files_checked);
	}

	result.problems = problems.take();
	return result;
}


DCDMVerification
dcdm_verify_auxiliary(fs::path auxiliary, boost::optional<fs::path> manifest)
{
	Problems problems;
	DCDMVerification result;

	auto const info = auxiliary / "AUXILIAR_INFO.txt";
	if (!dcp::filesystem::exists(info)) {
		result.problems.push_back(fmt::format("{} has no AUXILIAR_INFO.txt", auxiliary.string()));
		return result;
	}

	/* Every `what = path' line names a file, relative to the auxiliary folder */
	auto const text = read_file(info);
	vector<string> lines;
	boost::split(lines, string(text.begin(), text.end()), boost::is_any_of("\n"));
	std::set<string> named;
	boost::regex const use("^    .+ = (.*)$");
	for (auto const& line: lines) {
		boost::smatch m;
		if (boost::regex_match(line, m, use)) {
			if (m[1].str().empty()) {
				problems.add(fmt::format("AUXILIAR_INFO.txt gives no file in `{}'", boost::trim_copy(line)));
				continue;
			}
			auto const path = fs::weakly_canonical(auxiliary / m[1].str());
			named.insert(path.string());
			++result.files_checked;
			if (!dcp::filesystem::exists(path)) {
				problems.add(fmt::format("AUXILIAR_INFO.txt names {}, which does not exist", m[1].str()));
			}
		}
	}

	for (auto i = fs::recursive_directory_iterator(auxiliary); i != fs::recursive_directory_iterator(); ++i) {
		if (fs::is_regular_file(i->path()) && i->path().filename() != "AUXILIAR_INFO.txt" && !boost::starts_with(i->path().filename().string(), ".")) {
			auto const canonical = fs::weakly_canonical(i->path()).string();
			/* A text asset's fonts are named through the file that uses them, not one by one */
			if (!named.count(canonical) && i->path().extension() != ".ttf" && i->path().extension() != ".otf" && i->path().extension() != ".ttc") {
				problems.add(fmt::format("{} is not named by AUXILIAR_INFO.txt", i->path().lexically_relative(auxiliary).generic_string()));
			}
		}
	}

	if (manifest) {
		check_manifest(auxiliary, *manifest, problems, result.files_checked);
	}

	result.problems = problems.take();
	return result;
}


bool
dcdm_can_verify(fs::path folder)
{
	if (dcp::filesystem::exists(folder / "ASSETMAP") || dcp::filesystem::exists(folder / "ASSETMAP.xml")) {
		return false;
	}
	for (string file: { "DCDM_INFO.txt", "DCDM_INCOMPLETE.txt", "AUXILIAR_INFO.txt" }) {
		if (dcp::filesystem::exists(folder / file)) {
			return true;
		}
	}
	return false;
}


/** Add to @param found @param folder or, if it is not one to verify, those inside it.  Links are not followed, as
 *  one can lead back to a folder that holds it.
 */
static
void
find_in(fs::path const& folder, vector<fs::path>& found)
{
	if (dcdm_can_verify(folder)) {
		found.push_back(folder);
		return;
	}

	for (auto const& i: dcp::filesystem::directory_iterator(folder)) {
		boost::system::error_code ec;
		if (fs::symlink_status(i.path(), ec).type() != fs::directory_file) {
			continue;
		}
		try {
			find_in(i.path(), found);
		} catch (fs::filesystem_error&) {
			/* A folder that we may not read */
		}
	}
}


vector<fs::path>
dcdm_find(fs::path folder)
{
	vector<fs::path> found;
	folder = dcdm_canonical_folder(folder);
	if (dcp::filesystem::is_directory(folder)) {
		find_in(folder, found);
	}
	std::sort(found.begin(), found.end());
	return found;
}


DCDMVerification
dcdm_verify_folder(fs::path folder, boost::optional<fs::path> manifest)
{
	return dcp::filesystem::exists(folder / "AUXILIAR_INFO.txt") ? dcdm_verify_auxiliary(folder, manifest) : dcdm_verify(folder, manifest);
}


void
dcdm_verify_report(vector<std::pair<fs::path, DCDMVerification>> const& results, dcp::Formatter& formatter)
{
	auto document = formatter.document();
	auto body = formatter.body();

	formatter.heading("DCDM verification report");
	for (auto const& result: results) {
		formatter.subheading(formatter.process_string()(result.first.filename().string()));
		auto list = formatter.unordered_list();
		formatter.list_item(fmt::format("Files checked: {}", result.second.files_checked));
		if (result.second.ok()) {
			formatter.list_item("No errors found.", string("ok"));
		}
		for (auto const& problem: result.second.problems) {
			formatter.list_item(formatter.process_string()(problem), string("error"));
		}
	}
	formatter.finish();
}


void
dcdm_write_manifest(fs::path root, fs::path manifest)
{
	auto const hashes = hash_files(files_for_manifest(root, manifest));
	map<string, string> lines;
	for (auto const& i: hashes) {
		if (!i.second.error.empty()) {
			throw std::runtime_error(fmt::format("{} {}", i.first.string(), i.second.error));
		}
		lines[i.first.lexically_relative(root).generic_string()] = fmt::format("{}  {}  {}\n", i.second.digest, i.second.size, i.first.lexically_relative(root).generic_string());
	}

	string text;
	for (auto const& line: lines) {
		text += line.second;
	}
	dcdm_write_file(manifest, text);
}
