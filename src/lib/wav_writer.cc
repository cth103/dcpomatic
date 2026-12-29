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


#include "dcpomatic_assert.h"
#include "exceptions.h"
#include "wav_writer.h"
#include <fmt/format.h>
#include <boost/date_time/gregorian/gregorian.hpp>
#include <boost/date_time/posix_time/posix_time.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <vector>


using std::string;
using std::vector;


static
void
put32(uint8_t* p, uint32_t v)
{
	p[0] = v & 0xff;
	p[1] = (v >> 8) & 0xff;
	p[2] = (v >> 16) & 0xff;
	p[3] = (v >> 24) & 0xff;
}


static
void
put16(uint8_t* p, uint16_t v)
{
	p[0] = v & 0xff;
	p[1] = (v >> 8) & 0xff;
}


static
void
put_text(uint8_t* p, size_t size, string const& text)
{
	memcpy(p, text.data(), std::min(size, text.size()));
}


/** The RIFF header: fmt chunk, then the Broadcast Wave bext chunk (EBU Tech 3285, version 1, which RP 428-4 asks
 *  for) and the start of the data chunk; the sample data follows at wav_header_bytes.
 */
static
vector<uint8_t>
header(int sample_rate, uint32_t data_bytes)
{
	/* bext: the 602 bytes of Tech 3285 and the coding history (Tech 3285 R98), padded to an even length */
	string const history = fmt::format("A=PCM,F={},W=24,M=mono,T=DCP-o-matic\r\n", sample_rate);
	size_t const bext_size = 602 + history.size();
	size_t const padded = bext_size + (bext_size & 1);
	vector<uint8_t> h(36 + 8 + padded + 8);
	DCPOMATIC_ASSERT(h.size() == wav_header_bytes);

	memcpy(h.data(), "RIFF", 4);
	put32(h.data() + 4, h.size() - 8 + data_bytes);
	memcpy(h.data() + 8, "WAVEfmt ", 8);
	put32(h.data() + 16, 16);
	put16(h.data() + 20, 1);
	put16(h.data() + 22, 1);
	put32(h.data() + 24, sample_rate);
	put32(h.data() + 28, sample_rate * 3);
	put16(h.data() + 32, 3);
	put16(h.data() + 34, 24);

	memcpy(h.data() + 36, "bext", 4);
	put32(h.data() + 40, bext_size);
	auto bext = h.data() + 44;
	/* Description (256) is empty; Originator (32), OriginatorReference (32) empty */
	put_text(bext + 256, 32, "DCP-o-matic");
	auto const now = boost::posix_time::second_clock::local_time();
	put_text(bext + 320, 10, boost::gregorian::to_iso_extended_string(now.date()));
	put_text(bext + 330, 8, boost::posix_time::to_simple_string(now.time_of_day()).substr(0, 8));
	/* TimeReference (8), Version, UMID, loudness and reserved bytes stay zero but for the version */
	put16(bext + 346, 1);
	put_text(bext + 602, history.size(), history);

	auto data = h.data() + 36 + 8 + padded;
	memcpy(data, "data", 4);
	put32(data + 4, data_bytes);
	return h;
}


WAVWriter::WAVWriter(boost::filesystem::path path, int sample_rate)
	: _path(path)
	, _sample_rate(sample_rate)
	, _file(dcp::File(path, "wb"))
{
	if (!*_file) {
		throw FileError("Could not open WAV file for writing", path);
	}
	auto const h = header(_sample_rate, 0);
	_file->checked_write(h.data(), h.size());
}


WAVWriter::~WAVWriter()
{
	try {
		close();
	} catch (...) {}
}


int32_t
wav_sample(float value)
{
	/* The same conversion as libdcp's SoundAssetWriter, so that these files hold
	 * exactly the samples that a DCP made from the same film would.
	 */
	float constexpr clip = 1.0f - (1.0f / (1 << 23));
	float constexpr scale = (1 << 23);
	return static_cast<int32_t>(std::lround(std::max(-clip, std::min(clip, value)) * scale));
}


void
WAVWriter::write(float const* samples, int frames)
{
	DCPOMATIC_ASSERT(_file);

	if (static_cast<uint64_t>(_data_bytes) + static_cast<uint64_t>(frames) * 3 > std::numeric_limits<uint32_t>::max() - wav_header_bytes) {
		throw std::runtime_error(fmt::format("{} would be longer than the 4GiB that a WAV file can hold", _path.string()));
	}

	vector<uint8_t> out(frames * 3);
	for (int i = 0; i < frames; ++i) {
		auto const v = wav_sample(samples[i]);
		out[i * 3] = v & 0xff;
		out[i * 3 + 1] = (v >> 8) & 0xff;
		out[i * 3 + 2] = (v >> 16) & 0xff;
	}

	_file->checked_write(out.data(), out.size());
	_data_bytes += out.size();
}


void
WAVWriter::close()
{
	if (!_file) {
		return;
	}

	auto const h = header(_sample_rate, _data_bytes);
	_file->seek(0, SEEK_SET);
	_file->checked_write(h.data(), h.size());
	_file->close();
	_file = boost::none;
}
