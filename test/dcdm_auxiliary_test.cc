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
#include "lib/verify_dcp_job.h"
#include "lib/video_content.h"
#include "lib/wav_writer.h"
#include "test.h"
#include <dcp/filesystem.h>
#include <dcp/text_formatter.h>
#include <fmt/format.h>
#include <boost/algorithm/string.hpp>
#include <boost/test/unit_test.hpp>
#include <fstream>


using std::make_shared;
using std::shared_ptr;
using std::string;
using std::vector;


static
string
slurp(boost::filesystem::path path)
{
	std::ifstream in(path.string(), std::ios::binary);
	return string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}


static
void
spit(boost::filesystem::path path, string const& text)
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
	auto const src = boost::filesystem::path("build/test") / (name + "_src");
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
boost::filesystem::path
export_dcdm(shared_ptr<Film> film, string name, DCDMPictureFormat format = DCDMPictureFormat::J2K_LOSSLESS)
{
	auto const out = boost::filesystem::path("build/test") / name;
	dcp::filesystem::remove_all(out);
	auto job = make_shared<TranscodeJob>(film, TranscodeJob::ChangedBehaviour::IGNORE);
	job->set_encoder(make_shared<DCDMFilmEncoder>(film, job, out, format));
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
	auto const manifest = boost::filesystem::path("build/test/dcdm_verify_good_manifest.txt");
	dcdm_write_manifest(dcdm, manifest);
	BOOST_CHECK_MESSAGE(dcdm_verify(dcdm, manifest).ok(), boost::join(dcdm_verify(dcdm, manifest).problems, "\n"));

	auto bad = slurp(manifest);
	bad[0] = bad[0] == '0' ? '1' : '0';
	spit(manifest, bad);
	BOOST_CHECK(mentions(dcdm_verify(dcdm, manifest), "SHA-256"));

	/* It can be in the DCDM, and written again there */
	auto const inside = dcdm / "manifest.txt";
	dcdm_write_manifest(dcdm, inside);
	dcdm_write_manifest(dcdm, inside);
	BOOST_CHECK_MESSAGE(dcdm_verify(dcdm, inside).ok(), boost::join(dcdm_verify(dcdm, inside).problems, "\n"));

	/* The folder can be given in any way */
	auto const text = slurp(inside);
	BOOST_CHECK(!text.empty());
	dcdm_write_manifest(dcdm / "audio" / "..", inside);
	BOOST_CHECK(slurp(inside) == text);
	BOOST_CHECK(dcdm_verify(dcdm / "audio" / "..", inside).ok());
	dcdm_write_manifest(dcdm / ".", inside);
	BOOST_CHECK(slurp(inside) == text);
	BOOST_CHECK(dcdm_verify(dcdm / ".", inside).ok());

	/* There is nothing to list in an empty folder */
	auto const empty = boost::filesystem::path("build/test/dcdm_verify_good_empty");
	dcp::filesystem::create_directories(empty);
	BOOST_CHECK_THROW(dcdm_write_manifest(empty, manifest), std::runtime_error);
	dcp::filesystem::remove_all(empty);

	/* One that cannot be read is a problem, not a crash */
	dcp::filesystem::create_directories(dcdm / "folder");
	BOOST_CHECK(mentions(dcdm_verify(dcdm, dcdm / "folder"), "cannot be read"));
	dcp::filesystem::remove_all(dcdm / "folder");

	/* One that cannot be written is an error */
	BOOST_CHECK_THROW(dcdm_write_manifest(dcdm, dcdm / "no_such_folder" / "manifest.txt"), std::runtime_error);

	dcp::filesystem::remove_all(dcdm);
	dcp::filesystem::remove(manifest);
}


/** The job that DCP-o-matic Verifier runs checks DCDMs and auxiliary folders too, and finds them in a folder */
BOOST_AUTO_TEST_CASE(dcdm_verify_job_test)
{
	auto const folder = boost::filesystem::path("build/test/dcdm_verify_job");
	dcp::filesystem::remove_all(folder);
	dcp::filesystem::create_directories(folder);
	auto const good = export_dcdm(make_film("dcdm_verify_job_film", 0x40, 0), "dcdm_verify_job/good");
	auto const bad = export_dcdm(make_film("dcdm_verify_job_bad_film", 0x40, 0), "dcdm_verify_job/bad");
	auto const version = export_dcdm(make_film("dcdm_verify_job_version_film", 0x40, -6), "dcdm_verify_job/version");
	auto const auxiliary = folder / "auxiliary";
	dcdm_add_version(good, version, auxiliary, "quiet");
	dcp::filesystem::remove(bad / "audio" / "L.wav");

	/* Links must not be followed: one of these leads back to the folder being searched */
	boost::filesystem::create_directory_symlink(dcdm_canonical_path(folder), folder / "loop");
	boost::filesystem::create_directory_symlink(dcdm_canonical_path(good), folder / "link");

	vector<boost::filesystem::path> const expected = { dcdm_canonical_path(auxiliary), dcdm_canonical_path(bad), dcdm_canonical_path(good) };
	auto const found = dcdm_find(folder);
	BOOST_CHECK(found == expected);
	BOOST_CHECK(dcdm_find(good / "") == vector<boost::filesystem::path>{dcdm_canonical_path(good)});
	BOOST_CHECK(!dcdm_can_verify(folder));

	/* A DCP in the same folder is what must be checked */
	spit(good / "ASSETMAP.xml", "a DCP");
	BOOST_CHECK(!dcdm_can_verify(good));
	dcp::filesystem::remove(good / "ASSETMAP.xml");

	auto verify = [](boost::filesystem::path path) {
		auto job = make_shared<VerifyDCPJob>(vector<boost::filesystem::path>{path}, vector<dcp::DecryptedKDM>{}, dcp::VerificationOptions{});
		JobManager::instance()->add(job);
		wait_for_jobs();
		BOOST_REQUIRE(job->dcdm_result());
		BOOST_CHECK_EQUAL(job->finished_ok(), job->dcdm_result()->ok());
		return *job->dcdm_result();
	};
	BOOST_CHECK(verify(good).ok());
	BOOST_CHECK(verify(auxiliary).ok());
	auto const result = verify(bad);
	BOOST_CHECK(mentions(result, "L.wav"));

	auto const report = folder / "report.txt";
	{
		dcp::TextFormatter formatter(report);
		dcdm_verify_report({ {good, verify(good)}, {bad, result} }, formatter);
	}
	auto const text = slurp(report);
	BOOST_CHECK(text.find("No errors found.") != string::npos);
	BOOST_CHECK(text.find("L.wav is missing") != string::npos);

	/* An export that did not finish has no DCDM_INFO.txt, but is a DCDM to complain about */
	dcp::filesystem::rename(bad / "DCDM_INFO.txt", bad / "DCDM_INCOMPLETE.txt");
	BOOST_CHECK(!verify(bad).ok());

	boost::filesystem::remove_all(folder);
}


BOOST_AUTO_TEST_CASE(dcdm_verify_dpx_test)
{
	auto const dcdm = export_dcdm(make_film("dcdm_verify_dpx_film", 0x40, 0), "dcdm_verify_dpx_out", DCDMPictureFormat::DPX);
	auto const result = dcdm_verify(dcdm);
	BOOST_CHECK_MESSAGE(result.ok(), boost::join(result.problems, "\n"));

	auto const picture = dcdm / "frame_00000200.dpx";
	auto const whole = slurp(picture);
	spit(picture, whole.substr(0, whole.size() - 1));
	BOOST_CHECK(mentions(dcdm_verify(dcdm), "frame_00000200.dpx"));

	dcp::filesystem::remove_all(dcdm);
}


BOOST_AUTO_TEST_CASE(dcdm_verify_finds_damage_test)
{
	auto film = make_film("dcdm_verify_damage_film", 0x40, 0);
	auto const dcdm = export_dcdm(film, "dcdm_verify_damage_out");

	/* A missing picture, a picture that is not a codestream, a sound file cut short, and a pop that is gone */
	dcp::filesystem::remove(dcdm / "picture" / "00000100.pdc.j2c");
	spit(dcdm / "picture" / "00000101.pdc.j2c", "not a codestream");
	auto const whole = slurp(dcdm / "picture" / "00000102.pdc.j2c");
	spit(dcdm / "picture" / "00000102.pdc.j2c", whole.substr(0, whole.size() - 1));
	/* A COD marker of length 2 at the end of the file */
	spit(dcdm / "picture" / "00000103.pdc.j2c", string("\xff\x4f\xff\x52\x00\x02\xff\xd9", 8));
	auto cut = slurp(dcdm / "audio" / "L.wav");
	spit(dcdm / "audio" / "L.wav", cut.substr(0, cut.size() - 3));
	auto silent = slurp(dcdm / "audio" / "R.wav");
	std::fill(silent.begin() + wav_header_bytes, silent.begin() + wav_header_bytes + 3 * 48000 * 8, 0);
	spit(dcdm / "audio" / "R.wav", silent);

	auto const result = dcdm_verify(dcdm);
	BOOST_CHECK(mentions(result, "00000100.pdc.j2c"));
	BOOST_CHECK(mentions(result, "00000101.pdc.j2c"));
	BOOST_CHECK(mentions(result, "00000102.pdc.j2c: cut short"));
	BOOST_CHECK(mentions(result, "00000103.pdc.j2c: COD too short"));
	BOOST_CHECK(mentions(result, "L.wav"));
	BOOST_CHECK(mentions(result, "R.wav"));
	BOOST_CHECK(!result.ok());

	dcp::filesystem::remove_all(dcdm);
}


BOOST_AUTO_TEST_CASE(dcdm_add_version_stores_only_what_differs_test)
{
	auto const base = export_dcdm(make_film("dcdm_version_base_film", 0x40, 0), "dcdm_version_base");
	auto const version = export_dcdm(make_film("dcdm_version_louder_film", 0x40, -6), "dcdm_version_louder");
	auto const auxiliary = boost::filesystem::path("build/test/dcdm_version_auxiliary");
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
		boost::filesystem::remove_all(dir);
	}
	dcp::filesystem::remove_all(auxiliary);
}


BOOST_AUTO_TEST_CASE(dcdm_add_version_same_mix_stores_nothing_test)
{
	auto const base = export_dcdm(make_film("dcdm_same_mix_base_film", 0x40, 0), "dcdm_same_mix_base");
	auto const version = export_dcdm(make_film("dcdm_same_mix_copy_film", 0x40, 0), "dcdm_same_mix_copy");
	auto const auxiliary = boost::filesystem::path("build/test/dcdm_same_mix_auxiliary");
	dcp::filesystem::remove_all(auxiliary);

	dcdm_add_version(base, version, auxiliary, "copy");

	BOOST_CHECK(!dcp::filesystem::exists(auxiliary / "dcdm_same_mix_base"));
	BOOST_CHECK(slurp(auxiliary / "AUXILIAR_INFO.txt").find("sound C.wav = ../dcdm_same_mix_base/audio/C.wav") != string::npos);

	boost::filesystem::remove_all(base);
	dcp::filesystem::remove_all(auxiliary);
}


/** The paths in the index are right however the folders are given, and it keeps the names of the caption tracks */
BOOST_AUTO_TEST_CASE(dcdm_add_version_paths_test)
{
	auto const base = export_dcdm(make_film("dcdm_paths_base_film", 0x40, 0), "dcdm_paths_base");
	auto const version = export_dcdm(make_film("dcdm_paths_version_film", 0x40, -6), "dcdm_paths_version");
	auto const auxiliary = boost::filesystem::path("build/test/dcdm_paths_auxiliary");
	dcp::filesystem::remove_all(auxiliary);
	spit(version / "DCDM_INFO.txt", slurp(version / "DCDM_INFO.txt") + "  Track: 01_Catal_.xml = Català\n");

	/* A manifest in the DCDM is not one of its pictures */
	dcdm_write_manifest(base, base / "manifest.txt");

	/* A trailing slash, an absolute path and a relative one */
	dcdm_add_version(base.string() + "/", dcp::filesystem::absolute(version), auxiliary, "quiet");

	auto const info = slurp(auxiliary / "AUXILIAR_INFO.txt");
	BOOST_CHECK(info.find("  Picture: dcdm_paths_base/picture\n") != string::npos);
	BOOST_CHECK(info.find("  Track: 01_Catal_.xml = Català\n") != string::npos);
	BOOST_CHECK(info.find("sound C.wav = dcdm_paths_base/audio-quiet/C.wav\n") != string::npos);
	BOOST_CHECK(info.find("sound L.wav = ../dcdm_paths_base/audio/L.wav\n") != string::npos);
	auto const result = dcdm_verify_auxiliary(auxiliary);
	BOOST_CHECK_MESSAGE(result.ok(), boost::join(result.problems, "\n"));

	boost::filesystem::remove_all(base);
	dcp::filesystem::remove_all(auxiliary);
}


/** The index is right if the auxiliary folder is given as a link to a folder somewhere else */
BOOST_AUTO_TEST_CASE(dcdm_add_version_auxiliary_link_test)
{
	auto const base = export_dcdm(make_film("dcdm_auxiliary_link_base_film", 0x40, 0), "dcdm_auxiliary_link_base");
	auto const version = export_dcdm(make_film("dcdm_auxiliary_link_version_film", 0x40, -6), "dcdm_auxiliary_link_version");
	auto const elsewhere = boost::filesystem::path("build/test/dcdm_auxiliary_link_elsewhere");
	auto const link = boost::filesystem::path("build/test/dcdm_auxiliary_link");
	dcp::filesystem::remove_all(elsewhere);
	dcp::filesystem::create_directories(elsewhere / "auxiliary");
	boost::filesystem::remove(link);
	boost::filesystem::create_directory_symlink(boost::filesystem::absolute(elsewhere / "auxiliary"), link);

	dcdm_add_version(base, version, link, "quiet");

	auto const info = slurp(elsewhere / "auxiliary" / "AUXILIAR_INFO.txt");
	BOOST_CHECK(info.find("sound L.wav = ../../dcdm_auxiliary_link_base/audio/L.wav\n") != string::npos);
	for (auto const& auxiliary: { link, elsewhere / "auxiliary" }) {
		auto const result = dcdm_verify_auxiliary(auxiliary);
		BOOST_CHECK_MESSAGE(result.ok(), boost::join(result.problems, "\n"));
	}

	boost::filesystem::remove(link);
	dcp::filesystem::remove_all(base);
	dcp::filesystem::remove_all(elsewhere);
}


/** Nothing is lost when a version cannot be added */
BOOST_AUTO_TEST_CASE(dcdm_add_version_failure_keeps_version_test)
{
	auto const base = export_dcdm(make_film("dcdm_failure_base_film", 0x40, 0), "dcdm_failure_base");
	auto const version = export_dcdm(make_film("dcdm_failure_version_film", 0x40, -6), "dcdm_failure_version");
	auto const auxiliary = boost::filesystem::path("build/test/dcdm_failure_auxiliary");
	dcp::filesystem::remove_all(auxiliary);
	auto const sound = slurp(version / "audio" / "C.wav");

	/* The DCDM itself, and folders that would be deleted with the version */
	BOOST_CHECK_THROW(dcdm_add_version(base, base, auxiliary, "same"), std::runtime_error);
	BOOST_CHECK_THROW(dcdm_add_version(base, version, version / "auxiliary", "inside"), std::runtime_error);
	/* The DCDM by another name */
	auto const link = boost::filesystem::path("build/test/dcdm_failure_base_link");
	boost::filesystem::remove(link);
	boost::filesystem::create_directory_symlink(boost::filesystem::absolute(base), link);
	BOOST_CHECK_THROW(dcdm_add_version(base, link, auxiliary, "link"), std::runtime_error);
	boost::filesystem::remove(link);
	auto const other_case = boost::filesystem::path("build/test/DCDM_Failure_Base");
	if (boost::filesystem::exists(other_case)) {
		BOOST_CHECK_THROW(dcdm_add_version(base, other_case, auxiliary, "case"), std::runtime_error);
	}
	/* Auxiliary folders whose files would be in the DCDM */
	BOOST_CHECK_THROW(dcdm_add_version(base, version, base.parent_path(), "parent"), std::runtime_error);
	BOOST_CHECK_THROW(dcdm_add_version(base, version, base / "auxiliary", "in_dcdm"), std::runtime_error);
	BOOST_CHECK_THROW(dcdm_add_version(base, version, auxiliary, "two\nlines"), std::runtime_error);

	/* The folder that the version's new files would go to */
	auto const in_place = auxiliary / base.filename();
	dcp::filesystem::create_directories(auxiliary);
	dcp::filesystem::rename(version, in_place);
	BOOST_CHECK_THROW(dcdm_add_version(base, in_place, auxiliary, "in_place"), std::runtime_error);
	dcp::filesystem::rename(in_place, version);

	/* A file that is not part of the DCDM, which would be deleted */
	spit(version / "notes.txt", "notes");
	BOOST_CHECK_THROW(dcdm_add_version(base, version, auxiliary, "notes"), std::runtime_error);
	BOOST_CHECK(slurp(version / "notes.txt") == "notes");
	dcp::filesystem::remove(version / "notes.txt");

	/* A picture of the DCDM that cannot be read is not the same as the version's */
	auto const picture = base / "picture" / "00000010.pdc.j2c";
	boost::filesystem::permissions(picture, boost::filesystem::no_perms);
	BOOST_CHECK_THROW(dcdm_add_version(base, version, auxiliary, "quiet"), std::runtime_error);
	boost::filesystem::permissions(picture, boost::filesystem::owner_read | boost::filesystem::owner_write);

	/* The index cannot be written: a folder is in the way of its temporary file */
	dcp::filesystem::create_directories(auxiliary / "AUXILIAR_INFO.txt.tmp" / "in_the_way");
	BOOST_CHECK_THROW(dcdm_add_version(base, version, auxiliary, "quiet"), std::exception);

	BOOST_CHECK(dcp::filesystem::exists(base / "audio" / "C.wav"));
	BOOST_CHECK(slurp(version / "audio" / "C.wav") == sound);
	BOOST_CHECK(!dcp::filesystem::exists(auxiliary / "dcdm_failure_base" / "audio-quiet" / "C.wav"));
	BOOST_CHECK(!dcp::filesystem::exists(auxiliary / "AUXILIAR_INFO.txt"));

	for (auto const& dir: { base, version, auxiliary }) {
		boost::filesystem::remove_all(dir);
	}
}


/** A DCDM with Atmos in only one of its reels is good, and is not if that reel's Atmos goes */
BOOST_AUTO_TEST_CASE(dcdm_verify_atmos_in_one_reel_test)
{
	auto film = make_film("dcdm_verify_atmos_film", 0x40, 0);
	auto atmos = content_factory("test/data/atmos_0.mxf")[0];
	film->examine_and_add_content({atmos});
	BOOST_REQUIRE(!wait_for_jobs());
	film->set_sequence(false);
	atmos->set_position(film, dcpomatic::DCPTime());
	atmos->set_trim_end(dcpomatic::ContentTime::from_frames(atmos->full_length(film).frames_round(24) - 12, 24));
	film->set_reel_type(ReelType::CUSTOM);
	auto const atmos_end = atmos->end(film);
	BOOST_REQUIRE(atmos_end < film->length());
	film->set_custom_reel_boundaries({atmos_end});
	BOOST_REQUIRE_EQUAL(film->reels().size(), 2U);

	auto const dcdm = export_dcdm(film, "dcdm_verify_atmos_out");
	BOOST_REQUIRE(dcp::filesystem::exists(dcdm / "reel_01" / "atmos.mxf"));
	BOOST_REQUIRE(!dcp::filesystem::exists(dcdm / "reel_02" / "atmos.mxf"));
	auto const result = dcdm_verify(dcdm);
	BOOST_CHECK_MESSAGE(result.ok(), boost::join(result.problems, "\n"));

	/* A picture outside the reels is not compared with the DCDM's, so a version that has one is refused */
	auto const version = boost::filesystem::path("build/test/dcdm_atmos_in_one_reel_version");
	dcp::filesystem::remove_all(version);
	boost::filesystem::copy(dcdm, version, boost::filesystem::copy_options::recursive);
	spit(version / "extra.dpx", "a picture");
	BOOST_CHECK_THROW(dcdm_add_version(dcdm, version, "build/test/dcdm_atmos_in_one_reel_auxiliary", "extra"), std::runtime_error);
	BOOST_CHECK(slurp(version / "extra.dpx") == "a picture");
	dcp::filesystem::remove_all(version);

	dcp::filesystem::remove(dcdm / "reel_01" / "atmos.mxf");
	BOOST_CHECK(mentions(dcdm_verify(dcdm), "reel 1: no atmos.mxf"));

	dcp::filesystem::remove_all(dcdm);
}


BOOST_AUTO_TEST_CASE(dcdm_link_identical_pictures_test)
{
	auto const a = export_dcdm(make_film("dcdm_link_a_film", 0x40, 0), "dcdm_link_a");
	auto const b = export_dcdm(make_film("dcdm_link_b_film", 0x40, 0), "dcdm_link_b");

	auto const count = dcdm_link_identical_pictures(a, b);
	/* Every frame is the same, leader included */
	BOOST_CHECK_EQUAL(count, 192 + 24);
	BOOST_CHECK(boost::filesystem::equivalent(a / "picture" / "00000000.pdc.j2c", b / "picture" / "00000000.pdc.j2c"));
	BOOST_CHECK(boost::filesystem::equivalent(a / "picture" / "00000200.pdc.j2c", b / "picture" / "00000200.pdc.j2c"));
	/* The sound is not touched */
	BOOST_CHECK(!boost::filesystem::equivalent(a / "audio" / "C.wav", b / "audio" / "C.wav"));
	/* Both are still good DCDMs */
	BOOST_CHECK(dcdm_verify(a).ok());
	BOOST_CHECK(dcdm_verify(b).ok());
	/* Running it again changes nothing */
	BOOST_CHECK_EQUAL(dcdm_link_identical_pictures(a, b), 192 + 24);

	/* Adding a version whose pictures are links to the DCDM's leaves the DCDM's permissions alone */
	auto const permissions = boost::filesystem::status(a / "picture" / "00000000.pdc.j2c").permissions();
	auto const auxiliary = boost::filesystem::path("build/test/dcdm_link_auxiliary");
	dcp::filesystem::remove_all(auxiliary);
	dcdm_add_version(a, b, auxiliary, "linked");
	BOOST_CHECK(boost::filesystem::status(a / "picture" / "00000000.pdc.j2c").permissions() == permissions);
	dcp::filesystem::remove_all(auxiliary);

	/* A picture that differs stays its own */
	auto const c = export_dcdm(make_film("dcdm_link_c_film", 0x10, 0), "dcdm_link_c");
	auto const shared = dcdm_link_identical_pictures(a, c);
	BOOST_CHECK_EQUAL(shared, 192);
	BOOST_CHECK(!boost::filesystem::equivalent(a / "picture" / "00000200.pdc.j2c", c / "picture" / "00000200.pdc.j2c"));

	for (auto const& dir: { a, c }) {
		boost::filesystem::remove_all(dir);
	}
}
