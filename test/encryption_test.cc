/*
    Copyright (C) 2021 Carl Hetherington <cth@carlh.net>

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


#include "lib/config.h"
#include "lib/content_factory.h"
#include "lib/dcp_content.h"
#include "lib/dcp_examiner.h"
#include "lib/film.h"
#include "lib/make_dcp.h"
#include "lib/transcode_job.h"
#include "test.h"
#include <dcp/cpl.h>
#include <dcp/dcp.h>
#include <dcp/j2k_transcode.h>
#include <dcp/mono_j2k_picture_asset.h>
#include <dcp/reel.h>
#include <dcp/reel_picture_asset.h>
#include <dcp/reel_sound_asset.h>
#include <dcp/reel_text_asset.h>
#include <dcp/sound_asset.h>
#include <fmt/format.h>
#include <boost/test/unit_test.hpp>


using std::dynamic_pointer_cast;
using std::make_shared;
using std::shared_ptr;
using std::string;


BOOST_AUTO_TEST_CASE (smpte_dcp_with_subtitles_can_be_decrypted)
{
	auto content = content_factory("test/data/15s.srt");
	auto film = new_test_film("smpte_dcp_with_subtitles_can_be_decrypted", content);
	film->set_interop (false);
	film->set_encrypt_picture(true);
	film->set_encrypt_sound(true);
	film->set_encrypt_text(true);
	make_and_verify_dcp (
		film,
		{
			dcp::VerificationNote::Code::MISSING_CPL_METADATA,
			dcp::VerificationNote::Code::MISSED_CHECK_OF_ENCRYPTED,
			dcp::VerificationNote::Code::MISSED_CHECK_OF_ENCRYPTED,
			dcp::VerificationNote::Code::MISSING_SUBTITLE_LANGUAGE,
			dcp::VerificationNote::Code::MISSING_SUBTITLE_START_TIME,
		});

	dcp::DCP dcp (film->dir(film->dcp_name()));
	dcp.read ();
	BOOST_REQUIRE_EQUAL (dcp.cpls().size(), 1U);
	auto cpl = dcp.cpls()[0];
	BOOST_REQUIRE (cpl->file());

	auto signer = Config::instance()->signer_chain();
	BOOST_REQUIRE(signer->valid());

	auto const decrypted_kdm = film->make_kdm(*cpl->file(), dcp::LocalTime(), dcp::LocalTime());
	auto const kdm = decrypted_kdm.encrypt(signer, Config::instance()->decryption_chain()->leaf(), {}, dcp::Formulation::MODIFIED_TRANSITIONAL_1, true, 0);

	auto dcp_content = make_shared<DCPContent>(film->dir(film->dcp_name()));
	dcp_content->add_kdm (kdm);
	DCPExaminer examiner (dcp_content, false);
	BOOST_CHECK (examiner.kdm_valid());
}


BOOST_AUTO_TEST_CASE(encrypt_only_picture)
{
	auto picture = content_factory("test/data/flat_red.png")[0];
	auto text = content_factory("test/data/15s.srt")[0];
	auto film = new_test_film("encrypt_only_picture", { picture, text });
	film->set_encrypt_picture(true);
	film->set_encrypt_sound(false);
	film->set_encrypt_text(false);
	/* clairmeta says "Encrypted is not coherent for all reels" */
	make_and_verify_dcp(
		film,
		{
			dcp::VerificationNote::Code::MISSING_CPL_METADATA,
			dcp::VerificationNote::Code::MISSED_CHECK_OF_ENCRYPTED,
			dcp::VerificationNote::Code::PARTIALLY_ENCRYPTED,
			dcp::VerificationNote::Code::MISSING_SUBTITLE_LANGUAGE,
			dcp::VerificationNote::Code::INVALID_SUBTITLE_FIRST_TEXT_TIME,
		}, true, false);

	dcp::DCP dcp(film->dir(film->dcp_name()));
	dcp.read();
	BOOST_REQUIRE_EQUAL(dcp.cpls().size(), 1U);
	auto cpl = dcp.cpls()[0];
	BOOST_REQUIRE(cpl->file());

	auto dcp_picture = dynamic_pointer_cast<dcp::MonoJ2KPictureAsset>(cpl->reels()[0]->main_picture()->asset());
	auto reader = dcp_picture->start_read();
	auto frame = reader->get_frame(0);
	BOOST_CHECK_THROW(dcp::decompress_j2k(frame->data(), frame->size(), 0), dcp::J2KDecompressionError);
}


BOOST_AUTO_TEST_CASE(encrypt_only_sound)
{
	auto picture = content_factory("test/data/flat_red.png")[0];
	auto text = content_factory("test/data/15s.srt")[0];
	auto film = new_test_film("encrypt_only_picture", { picture, text });
	film->set_encrypt_picture(false);
	film->set_encrypt_sound(true);
	film->set_encrypt_text(false);
	/* clairmeta says "Encrypted is not coherent for all reels" */
	make_and_verify_dcp(
		film,
		{
			dcp::VerificationNote::Code::MISSING_CPL_METADATA,
			dcp::VerificationNote::Code::MISSED_CHECK_OF_ENCRYPTED,
			dcp::VerificationNote::Code::PARTIALLY_ENCRYPTED,
			dcp::VerificationNote::Code::MISSING_SUBTITLE_LANGUAGE,
			dcp::VerificationNote::Code::INVALID_SUBTITLE_FIRST_TEXT_TIME,
		}, true, false);

	dcp::DCP dcp(film->dir(film->dcp_name()));
	dcp.read();
	BOOST_REQUIRE_EQUAL(dcp.cpls().size(), 1U);
	auto cpl = dcp.cpls()[0];
	BOOST_REQUIRE(cpl->file());

	auto dcp_sound = dynamic_pointer_cast<dcp::SoundAsset>(cpl->reels()[0]->main_sound()->asset());
	auto reader = dcp_sound->start_read();
	auto frame = reader->get_frame(0);
	int zeros = 0;
	for (int i = 0; i < 1024; ++i) {
		zeros += frame->data()[i] == 0;
	}
	BOOST_CHECK(zeros != 1024);
}


BOOST_AUTO_TEST_CASE(encrypt_only_text)
{
	auto picture = content_factory("test/data/flat_red.png")[0];
	auto text = content_factory("test/data/15s.srt")[0];
	auto film = new_test_film("encrypt_only_picture", { picture, text });
	film->set_encrypt_picture(false);
	film->set_encrypt_sound(false);
	film->set_encrypt_text(true);
	make_and_verify_dcp(
		film,
		{
			dcp::VerificationNote::Code::MISSING_CPL_METADATA,
			dcp::VerificationNote::Code::MISSED_CHECK_OF_ENCRYPTED,
			dcp::VerificationNote::Code::PARTIALLY_ENCRYPTED,
		});

	dcp::DCP dcp(film->dir(film->dcp_name()));
	dcp.read();
	BOOST_REQUIRE_EQUAL(dcp.cpls().size(), 1U);
	auto cpl = dcp.cpls()[0];
	BOOST_REQUIRE(cpl->file());

	auto dcp_subtitle = dynamic_pointer_cast<dcp::TextAsset>(cpl->reels()[0]->main_subtitle()->asset());
	BOOST_CHECK_THROW(dcp_subtitle->xml_as_string(), dcp::ProgrammingError);
}



/** @return true if the picture MXF of the DCP that was made for this film is encrypted */
static
bool
picture_encrypted(shared_ptr<const Film> film)
{
	auto const file = find_file(film->dir(film->dcp_name()), "j2c_");
	return dcp::MonoJ2KPictureAsset(file).encrypted();
}


/** Check that unencrypted assets from a DCP are not copied into a DCP that should be encrypted */
BOOST_AUTO_TEST_CASE(unencrypted_assets_are_not_copied_into_encrypted_dcp)
{
	auto source = new_test_film("unencrypted_assets_are_not_copied_into_encrypted_dcp_source", content_factory("test/data/red_24_with_sine.mp4"));
	make_dcp(source, TranscodeJob::ChangedBehaviour::IGNORE);
	BOOST_REQUIRE(!wait_for_jobs());

	for (auto encrypt: { false, true }) {
		auto film = new_test_film(
			fmt::format("unencrypted_assets_are_not_copied_into_encrypted_dcp_{}", encrypt ? "encrypted" : "plain"),
			{ make_shared<DCPContent>(source->dir(source->dcp_name())) }
			);
		film->set_reuse_behaviour(Film::ReuseBehaviour::COPY);
		film->set_encrypt_picture(encrypt);
		film->set_encrypt_sound(encrypt);
		/* Check that this test is really about copying */
		BOOST_CHECK_EQUAL(film->reusable_dcp_assets().empty(), encrypt);
		make_dcp(film, TranscodeJob::ChangedBehaviour::IGNORE);
		BOOST_REQUIRE(!wait_for_jobs());

		BOOST_CHECK_EQUAL(picture_encrypted(film), encrypt);
		auto const sound = find_file(film->dir(film->dcp_name()), "pcm_");
		BOOST_CHECK_EQUAL(dcp::SoundAsset(sound).encrypted(), encrypt);
	}
}


/** @return true if the picture that the CPL of the DCP for this film refers to is encrypted */
static
bool
cpl_picture_encrypted(shared_ptr<const Film> film)
{
	dcp::DCP dcp(film->dir(film->dcp_name()));
	dcp.read();
	BOOST_REQUIRE_EQUAL(dcp.cpls().size(), 1U);
	auto picture = dynamic_pointer_cast<dcp::MonoJ2KPictureAsset>(dcp.cpls()[0]->reels()[0]->main_picture()->asset());
	BOOST_REQUIRE(picture);
	return picture->encrypted();
}


/** Check that a picture made without encryption is not re-used when the picture must now be encrypted,
 *  even though the sound is encrypted both times.
 */
BOOST_AUTO_TEST_CASE(picture_encryption_change_does_not_reuse_picture_when_sound_is_encrypted)
{
	auto film = new_test_film("picture_encryption_change_does_not_reuse_picture_when_sound_is_encrypted", content_factory("test/data/red_24_with_sine.mp4"));
	film->set_encrypt_picture(false);
	film->set_encrypt_sound(true);
	make_dcp(film, TranscodeJob::ChangedBehaviour::IGNORE);
	BOOST_REQUIRE(!wait_for_jobs());
	BOOST_CHECK(!picture_encrypted(film));

	film->set_encrypt_picture(true);
	make_dcp(film, TranscodeJob::ChangedBehaviour::IGNORE);
	BOOST_REQUIRE(!wait_for_jobs());
	BOOST_CHECK(cpl_picture_encrypted(film));
}


/** Check that an unencrypted picture from a DCP is not copied when only the picture must be encrypted */
BOOST_AUTO_TEST_CASE(unencrypted_picture_is_not_copied_when_only_picture_is_encrypted)
{
	auto source = new_test_film("unencrypted_picture_is_not_copied_when_only_picture_is_encrypted_source", content_factory("test/data/red_24_with_sine.mp4"));
	make_dcp(source, TranscodeJob::ChangedBehaviour::IGNORE);
	BOOST_REQUIRE(!wait_for_jobs());

	auto film = new_test_film("unencrypted_picture_is_not_copied_when_only_picture_is_encrypted", { make_shared<DCPContent>(source->dir(source->dcp_name())) });
	film->set_reuse_behaviour(Film::ReuseBehaviour::COPY);
	film->set_encrypt_picture(true);
	film->set_encrypt_sound(false);
	for (auto const& asset: film->reusable_dcp_assets()) {
		BOOST_CHECK(asset.type() != DCPAsset::Type::VIDEO);
	}
	make_dcp(film, TranscodeJob::ChangedBehaviour::IGNORE);
	BOOST_REQUIRE(!wait_for_jobs());

	BOOST_CHECK(cpl_picture_encrypted(film));
}


/** Check that a remembered picture which cannot be read is made again, rather than making the DCP fail */
BOOST_AUTO_TEST_CASE(unreadable_remembered_picture_is_made_again_test)
{
	auto film = new_test_film("unreadable_remembered_picture_is_made_again_test", content_factory("test/data/red_24_with_sine.mp4"));
	make_dcp(film, TranscodeJob::ChangedBehaviour::IGNORE);
	BOOST_REQUIRE(!wait_for_jobs());

	/* Leave an empty picture where the remembered one was */
	{
		dcp::File empty(find_file(film->dir(film->dcp_name()), "j2c_"), "wb");
	}

	make_dcp(film, TranscodeJob::ChangedBehaviour::IGNORE);
	BOOST_REQUIRE(!wait_for_jobs());
}


/** Check that when only some reels of a DCP are encrypted, those that are not are not copied into a DCP
 *  that should be encrypted.
 */
BOOST_AUTO_TEST_CASE(unencrypted_reels_are_not_copied_into_encrypted_dcp)
{
	auto make_source = [](string name, bool encrypt) {
		auto film = new_test_film(name, { content_factory("test/data/flat_red.png")[0], content_factory("test/data/flat_green.png")[0] });
		film->set_reel_type(ReelType::BY_VIDEO_CONTENT);
		film->set_encrypt_picture(encrypt);
		film->set_encrypt_sound(encrypt);
		make_dcp(film, TranscodeJob::ChangedBehaviour::IGNORE);
		BOOST_REQUIRE(!wait_for_jobs());
		dcp::DCP dcp(film->dir(film->dcp_name()));
		dcp.read();
		BOOST_REQUIRE_EQUAL(dcp.cpls().size(), 1U);
		return dcp.cpls()[0];
	};

	auto encrypted = make_source("unencrypted_reels_are_not_copied_into_encrypted_dcp_source1", true);
	auto plain = make_source("unencrypted_reels_are_not_copied_into_encrypted_dcp_source2", false);

	/* Make a DCP with one encrypted reel and one which is not */
	boost::filesystem::path const mixed = "build/test/unencrypted_reels_are_not_copied_into_encrypted_dcp_mixed";
	boost::filesystem::remove_all(mixed);
	boost::filesystem::create_directories(mixed);
	auto cpl = make_shared<dcp::CPL>("mixed", dcp::ContentKind::TRAILER, dcp::Standard::SMPTE);
	for (auto reel: { encrypted->reels()[0], plain->reels()[1] }) {
		for (auto asset: reel->file_assets()) {
			auto const file = *asset->asset_ref()->file();
			boost::filesystem::copy_file(file, mixed / file.filename());
			asset->asset_ref()->set_file(mixed / file.filename());
		}
		cpl->add(reel);
	}
	dcp::DCP dcp(mixed);
	dcp.add(cpl);
	dcp.write_xml();

	auto film = new_test_film("unencrypted_reels_are_not_copied_into_encrypted_dcp", { make_shared<DCPContent>(mixed) });
	film->set_reel_type(ReelType::BY_VIDEO_CONTENT);
	film->set_reuse_behaviour(Film::ReuseBehaviour::COPY);

	for (auto encrypt: { false, true }) {
		film->set_encrypt_picture(encrypt);
		film->set_encrypt_sound(encrypt);
		auto const reusable = film->reusable_dcp_assets();
		/* One picture and one sound */
		BOOST_CHECK_EQUAL(reusable.size(), 2U);
		for (auto const& asset: reusable) {
			BOOST_CHECK_EQUAL(asset.encrypted(), encrypt);
		}
	}
}
