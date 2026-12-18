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


/** @file  test/dcdm_auxiliary_test.cc
 *  @brief Tests of the DCDM auxiliary folder, the picture links and the DCDM verifier.
 *  @ingroup feature
 */


#include "lib/audio_content.h"
#include "lib/content.h"
#include "lib/content_factory.h"
#include "lib/dcdm_auxiliary.h"
#include "lib/dcdm_film_encoder.h"
#include "lib/dcdm_verify.h"
#include "lib/dpx_writer.h"
#include "lib/film.h"
#include "lib/image.h"
#include "lib/job_manager.h"
#include "lib/transcode_job.h"
#include "lib/video_content.h"
#include "lib/wav_writer.h"
#include "test.h"
#include <dcp/filesystem.h>
#include <fmt/format.h>
#include <boost/algorithm/string.hpp>
#include <boost/test/unit_test.hpp>
#include <fstream>


using std::make_shared;
using std::shared_ptr;
using std::string;
using std::vector;
namespace fs = boost::filesystem;


static
string
slurp(fs::path path)
{
	std::ifstream in(path.string(), std::ios::binary);
	return string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}


static
void
spit(fs::path path, string const& text)
{
	std::ofstream out(path.string(), std::ios::binary | std::ios::trunc);
	out << text;
}


/** A film of 24 DPX frames, each of one grey level, and a sound file at @param gain */
static
shared_ptr<Film>
make_film(string name, int grey, float gain)
{
	auto film = new_test_film(name);
	auto const src = fs::path("build/test") / (name + "_src");
	dcp::filesystem::remove_all(src);
	dcp::filesystem::create_directories(src);
	auto image = make_shared<Image>(AV_PIX_FMT_XYZ12LE, dcp::Size(64, 48), Image::Alignment::COMPACT);
	for (int i = 0; i < 24; ++i) {
		memset(image->data()[0], grey, 48 * image->stride()[0]);
		write_dpx(src / fmt::format("src_{:04d}.dpx", i), image);
	}
	auto picture = content_factory(src)[0];
	film->examine_and_add_content({picture});
	BOOST_REQUIRE(!wait_for_jobs());
	picture->set_video_frame_rate(film, 24);

	auto sound = content_factory("test/data/L.wav")[0];
	film->examine_and_add_content({sound});
	BOOST_REQUIRE(!wait_for_jobs());
	sound->set_position(film, dcpomatic::DCPTime());
	sound->audio->set_gain(gain);
	return film;
}


static
fs::path
export_dcdm(shared_ptr<Film> film, string name)
{
	auto const out = fs::path("build/test") / name;
	dcp::filesystem::remove_all(out);
	auto job = make_shared<TranscodeJob>(film, TranscodeJob::ChangedBehaviour::IGNORE);
	job->set_encoder(make_shared<DCDMFilmEncoder>(film, job, out));
	JobManager::instance()->add(job);
	BOOST_REQUIRE(!wait_for_jobs());
	return out;
}


static
bool
mentions(DCDMVerification const& result, string const& what)
{
	for (auto const& problem: result.problems) {
		if (problem.find(what) != string::npos) {
			return true;
		}
	}
	return false;
}


BOOST_AUTO_TEST_CASE(dcdm_same_sound_tolerates_one_lsb_test)
{
	auto film = make_film("dcdm_same_sound_film", 0x40, 0);
	auto const dcdm = export_dcdm(film, "dcdm_same_sound_out");
	auto const wav = dcdm / "audio" / "C.wav";

	/* A sample far from the header and the pops, changed by 1 and then by 2 */
	auto const original = slurp(wav);
	auto changed = original;
	size_t const at = wav_header_bytes + 3 * (192 * 2000 + 100);
	changed[at] = static_cast<char>(changed[at] + 1);
	auto const near = dcdm.string() + "_near.wav";
	spit(near, changed);
	BOOST_CHECK(dcdm_same_sound(wav, near));

	changed[at] = static_cast<char>(original[at] + 2);
	spit(near, changed);
	BOOST_CHECK(!dcdm_same_sound(wav, near));

	/* Another length is another sound */
	spit(near, original.substr(0, original.size() - 3));
	BOOST_CHECK(!dcdm_same_sound(wav, near));

	dcp::filesystem::remove_all(dcdm);
	dcp::filesystem::remove(near);
}


BOOST_AUTO_TEST_CASE(dcdm_verify_good_dcdm_test)
{
	auto film = make_film("dcdm_verify_good_film", 0x40, 0);
	auto const dcdm = export_dcdm(film, "dcdm_verify_good_out");

	auto const result = dcdm_verify(dcdm);
	BOOST_CHECK_MESSAGE(result.ok(), boost::join(result.problems, "\n"));
	BOOST_CHECK_GT(result.files_checked, 192 + 24);

	/* A manifest written for it checks, and one with a changed byte does not */
	auto const manifest = fs::path("build/test/dcdm_verify_good_manifest.txt");
	dcdm_write_manifest(dcdm, manifest);
	BOOST_CHECK_MESSAGE(dcdm_verify(dcdm, manifest).ok(), boost::join(dcdm_verify(dcdm, manifest).problems, "\n"));

	auto bad = slurp(manifest);
	bad[0] = bad[0] == '0' ? '1' : '0';
	spit(manifest, bad);
	BOOST_CHECK(mentions(dcdm_verify(dcdm, manifest), "SHA-256"));

	dcp::filesystem::remove_all(dcdm);
	dcp::filesystem::remove(manifest);
}


BOOST_AUTO_TEST_CASE(dcdm_verify_finds_damage_test)
{
	auto film = make_film("dcdm_verify_damage_film", 0x40, 0);
	auto const dcdm = export_dcdm(film, "dcdm_verify_damage_out");

	/* A missing picture, a picture that is not a codestream, a sound file cut short, and a pop that is gone */
	dcp::filesystem::remove(dcdm / "picture" / "00000100.pdc.j2c");
	spit(dcdm / "picture" / "00000101.pdc.j2c", "not a codestream");
	auto cut = slurp(dcdm / "audio" / "L.wav");
	spit(dcdm / "audio" / "L.wav", cut.substr(0, cut.size() - 3));
	auto silent = slurp(dcdm / "audio" / "R.wav");
	std::fill(silent.begin() + wav_header_bytes, silent.begin() + wav_header_bytes + 3 * 48000 * 8, 0);
	spit(dcdm / "audio" / "R.wav", silent);

	auto const result = dcdm_verify(dcdm);
	BOOST_CHECK(mentions(result, "00000100.pdc.j2c"));
	BOOST_CHECK(mentions(result, "00000101.pdc.j2c"));
	BOOST_CHECK(mentions(result, "L.wav"));
	BOOST_CHECK(mentions(result, "R.wav"));
	BOOST_CHECK(!result.ok());

	dcp::filesystem::remove_all(dcdm);
}


BOOST_AUTO_TEST_CASE(dcdm_add_version_stores_only_what_differs_test)
{
	auto const base = export_dcdm(make_film("dcdm_version_base_film", 0x40, 0), "dcdm_version_base");
	auto const version = export_dcdm(make_film("dcdm_version_louder_film", 0x40, -6), "dcdm_version_louder");
	auto const auxiliary = fs::path("build/test/dcdm_version_auxiliary");
	dcp::filesystem::remove_all(auxiliary);

	dcdm_add_version(base, version, auxiliary, "quiet");

	BOOST_CHECK(!dcp::filesystem::exists(version));
	auto const stored = auxiliary / "dcdm_version_base" / "audio-quiet";
	/* The sound is on channel C only; every silent channel is the DCDM's */
	BOOST_CHECK(dcp::filesystem::exists(stored / "C.wav"));
	BOOST_CHECK(!dcp::filesystem::exists(stored / "L.wav"));
	BOOST_CHECK(!dcp::filesystem::exists(stored / "LFE.wav"));

	auto const info = slurp(auxiliary / "AUXILIAR_INFO.txt");
	BOOST_CHECK(info.find("VERSION quiet") != string::npos);
	BOOST_CHECK(info.find("sound C.wav = dcdm_version_base/audio-quiet/C.wav") != string::npos);
	BOOST_CHECK(info.find("sound L.wav = ../dcdm_version_base/audio/L.wav") != string::npos);

	auto const result = dcdm_verify_auxiliary(auxiliary);
	BOOST_CHECK_MESSAGE(result.ok(), boost::join(result.problems, "\n"));

	/* A name that is taken, and a picture that is not the DCDM's, change nothing */
	auto const again = export_dcdm(make_film("dcdm_version_again_film", 0x40, -6), "dcdm_version_again");
	BOOST_CHECK_THROW(dcdm_add_version(base, again, auxiliary, "quiet"), std::runtime_error);
	BOOST_CHECK(dcp::filesystem::exists(again / "audio" / "C.wav"));

	auto const other_picture = export_dcdm(make_film("dcdm_version_dark_film", 0x10, -6), "dcdm_version_dark");
	BOOST_CHECK_THROW(dcdm_add_version(base, other_picture, auxiliary, "dark"), std::runtime_error);
	BOOST_CHECK(dcp::filesystem::exists(other_picture / "audio" / "C.wav"));

	for (auto const& dir: { base, again, other_picture }) {
		fs::remove_all(dir);
	}
	dcp::filesystem::remove_all(auxiliary);
}


BOOST_AUTO_TEST_CASE(dcdm_add_version_same_mix_stores_nothing_test)
{
	auto const base = export_dcdm(make_film("dcdm_same_mix_base_film", 0x40, 0), "dcdm_same_mix_base");
	auto const version = export_dcdm(make_film("dcdm_same_mix_copy_film", 0x40, 0), "dcdm_same_mix_copy");
	auto const auxiliary = fs::path("build/test/dcdm_same_mix_auxiliary");
	dcp::filesystem::remove_all(auxiliary);

	dcdm_add_version(base, version, auxiliary, "copy");

	BOOST_CHECK(!dcp::filesystem::exists(auxiliary / "dcdm_same_mix_base"));
	BOOST_CHECK(slurp(auxiliary / "AUXILIAR_INFO.txt").find("sound C.wav = ../dcdm_same_mix_base/audio/C.wav") != string::npos);

	fs::remove_all(base);
	dcp::filesystem::remove_all(auxiliary);
}


BOOST_AUTO_TEST_CASE(dcdm_link_identical_pictures_test)
{
	auto const a = export_dcdm(make_film("dcdm_link_a_film", 0x40, 0), "dcdm_link_a");
	auto const b = export_dcdm(make_film("dcdm_link_b_film", 0x40, 0), "dcdm_link_b");

	auto const count = dcdm_link_identical_pictures(a, b);
	/* Every frame is the same, leader included */
	BOOST_CHECK_EQUAL(count, 192 + 24);
	BOOST_CHECK(fs::equivalent(a / "picture" / "00000000.pdc.j2c", b / "picture" / "00000000.pdc.j2c"));
	BOOST_CHECK(fs::equivalent(a / "picture" / "00000200.pdc.j2c", b / "picture" / "00000200.pdc.j2c"));
	/* The sound is not touched */
	BOOST_CHECK(!fs::equivalent(a / "audio" / "C.wav", b / "audio" / "C.wav"));
	/* Both are still good DCDMs */
	BOOST_CHECK(dcdm_verify(a).ok());
	BOOST_CHECK(dcdm_verify(b).ok());
	/* Running it again changes nothing */
	BOOST_CHECK_EQUAL(dcdm_link_identical_pictures(a, b), 192 + 24);

	/* A picture that differs stays its own */
	auto const c = export_dcdm(make_film("dcdm_link_c_film", 0x10, 0), "dcdm_link_c");
	auto const shared = dcdm_link_identical_pictures(a, c);
	BOOST_CHECK_EQUAL(shared, 192);
	BOOST_CHECK(!fs::equivalent(a / "picture" / "00000200.pdc.j2c", c / "picture" / "00000200.pdc.j2c"));

	for (auto const& dir: { a, b, c }) {
		fs::remove_all(dir);
	}
}
