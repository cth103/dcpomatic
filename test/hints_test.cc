/*
    Copyright (C) 2020-2022 Carl Hetherington <cth@carlh.net>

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


#include "lib/audio_content.h"
#include "lib/config.h"
#include "lib/constants.h"
#include "lib/content.h"
#include "lib/content_factory.h"
#include "lib/cross.h"
#include "lib/dcp_content.h"
#include "lib/dcp_text_track.h"
#include "lib/film.h"
#include "lib/font.h"
#include "lib/hints.h"
#include "lib/text_content.h"
#include "lib/text_type.h"
#include "test.h"
#include <boost/test/unit_test.hpp>
#include <algorithm>


using std::make_shared;
using std::shared_ptr;
using std::string;
using std::vector;
using boost::optional;


vector<string> current_hints;


static
void
collect_hint (string hint)
{
	current_hints.push_back (hint);
}


static
vector<string>
get_hints (shared_ptr<Film> film)
{
	current_hints.clear ();
	Hints hints (film);
	/* None of our tests need the audio analysis, and it is quite time-consuming */
	hints.disable_audio_analysis ();
	hints.Hint.connect (collect_hint);
	hints.start ();
	hints.join ();
	while (signal_manager->ui_idle()) {}
	hints.rethrow();
	return current_hints;
}


static
bool
has_hint(vector<string> const& hints, string const& message)
{
	return std::any_of(hints.begin(), hints.end(), [&message](string const& hint) {
		return hint.find(message) != string::npos;
	});
}


static
void
check (TextType type, string name, optional<string> expected_hint = optional<string>())
{
	auto film = new_test_film(name);
	auto content = content_factory("test/data/" + name + ".srt")[0];
	content->text.front()->set_type (type);
	content->text.front()->set_language (dcp::LanguageTag("en-US"));
	if (is_closed(type)) {
		content->text.front()->set_dcp_track(DCPTextTrack("English", dcp::LanguageTag("en-US")));
	}
	film->examine_and_add_content({content});
	film->set_audio_channels(8);
	BOOST_REQUIRE (!wait_for_jobs());
	auto hints = get_hints (film);

	if (expected_hint) {
		BOOST_REQUIRE_EQUAL (hints.size(), 1U);
		BOOST_CHECK_EQUAL (hints[0], *expected_hint);
	} else {
		string message;
		for (auto hint: hints) {
			message += hint + "\n";
		}
		BOOST_CHECK_MESSAGE(hints.empty(), "Found: " << message);
	}
}


auto const NO_TRACK = string("At least one piece of closed caption content has no DCP track");
auto const NO_LANGUAGE = string("At least one DCP track of closed caption content has no language");


BOOST_AUTO_TEST_SUITE(test_hints)


/** A closed caption asset takes its language from the DCP track, so a track without one, or no track at all,
 *  gives a hint; a track with a language does not.
 */
BOOST_AUTO_TEST_CASE(hint_closed_caption_without_language)
{
	for (auto type: { TextType::CLOSED_CAPTION, TextType::CLOSED_SUBTITLE }) {

		{
			auto const name = fmt::format("hint_closed_caption_without_language_{}_no_track", text_type_to_string(type));
			auto content = content_factory("test/data/short.srt")[0];
			auto film = new_test_film(name, { content });
			content->text.front()->set_type(type);
			content->text.front()->set_language(dcp::LanguageTag("en-US"));
			auto const hints = get_hints(film);
			BOOST_CHECK_MESSAGE(has_hint(hints, NO_TRACK), name << " no track");
			BOOST_CHECK_MESSAGE(!has_hint(hints, NO_LANGUAGE), name << " no language");
		}

		{
			auto const name = fmt::format("hint_closed_caption_without_language_{}_no_language", text_type_to_string(type));
			auto content = content_factory("test/data/short.srt")[0];
			auto film = new_test_film(name, { content });
			content->text.front()->set_type(type);
			content->text.front()->set_language(dcp::LanguageTag("en-US"));
			content->text.front()->set_dcp_track(DCPTextTrack("English", boost::none));
			auto const hints = get_hints(film);
			BOOST_CHECK_MESSAGE(!has_hint(hints, NO_TRACK), name << " no track");
			BOOST_CHECK_MESSAGE(has_hint(hints, NO_LANGUAGE), name << " no language");
		}

		{
			auto const name = fmt::format("hint_closed_caption_without_language_{}_track_with_language", text_type_to_string(type));
			auto content = content_factory("test/data/short.srt")[0];
			auto film = new_test_film(name, { content });
			content->text.front()->set_type(type);
			content->text.front()->set_language(dcp::LanguageTag("en-US"));
			content->text.front()->set_dcp_track(DCPTextTrack("English", dcp::LanguageTag("en-US")));
			auto const hints = get_hints(film);
			BOOST_CHECK_MESSAGE(!has_hint(hints, NO_TRACK), name << " no track");
			BOOST_CHECK_MESSAGE(!has_hint(hints, NO_LANGUAGE), name << " no language");
		}
	}
}


BOOST_AUTO_TEST_CASE(no_closed_caption_hint_with_open_subtitles)
{
	auto content = content_factory("test/data/short.srt")[0];
	auto film = new_test_film("hint_closed_caption_without_language_open", { content });
	content->text.front()->set_type(TextType::OPEN_SUBTITLE);
	content->text.front()->set_language(dcp::LanguageTag("en-US"));
	auto const hints = get_hints(film);
	BOOST_CHECK(!has_hint(hints, NO_TRACK));
	BOOST_CHECK(!has_hint(hints, NO_LANGUAGE));
}


BOOST_AUTO_TEST_CASE(no_closed_caption_hint_with_no_closed_captions)
{
	auto none = new_test_film("hint_closed_caption_without_language_none", content_factory("test/data/flat_red.png"));
	auto const none_hints = get_hints(none);
	BOOST_CHECK(!has_hint(none_hints, NO_TRACK));
	BOOST_CHECK(!has_hint(none_hints, NO_LANGUAGE));
}


BOOST_AUTO_TEST_CASE(no_closed_caption_hint_with_unused_captions)
{
	auto unused_content = content_factory("test/data/short.srt")[0];
	auto unused = new_test_film("hint_closed_caption_without_language_unused", { unused_content });
	unused_content->text.front()->set_type(TextType::CLOSED_CAPTION);
	unused_content->text.front()->set_use(false);
	auto const unused_hints = get_hints(unused);
	BOOST_CHECK(!has_hint(unused_hints, NO_TRACK));
	BOOST_CHECK(!has_hint(unused_hints, NO_LANGUAGE));
}


BOOST_AUTO_TEST_CASE(no_closed_caption_hint_with_trimmed_away_captions)
{
	auto const name = fmt::format("hint_closed_caption_without_language_trimmed_away");
	auto film = new_test_film(name);
	auto content = content_factory("test/data/short.srt")[0];
	content->text.front()->set_type(TextType::CLOSED_CAPTION);
	film->examine_and_add_content({content});
	BOOST_REQUIRE(!wait_for_jobs());
	content->set_trim_start(film, dcpomatic::ContentTime::from_seconds(content->full_length(film).seconds()));
	auto const hints = get_hints(film);
	BOOST_CHECK_MESSAGE(!has_hint(hints, NO_TRACK), name << " no track");
	BOOST_CHECK_MESSAGE(!has_hint(hints, NO_LANGUAGE), name << " no language");
}


BOOST_AUTO_TEST_CASE(no_closed_caption_hint_with_interop)
{
	auto interop = new_test_film("hint_closed_caption_without_language_interop");
	auto interop_content = content_factory("test/data/short.srt")[0];
	interop_content->text.front()->set_type(TextType::CLOSED_CAPTION);
	interop->examine_and_add_content({interop_content});
	BOOST_REQUIRE(!wait_for_jobs());
	interop->set_interop(true);
	auto const interop_hints = get_hints(interop);
	BOOST_CHECK(!has_hint(interop_hints, NO_TRACK));
	BOOST_CHECK(!has_hint(interop_hints, NO_LANGUAGE));
}


BOOST_AUTO_TEST_CASE (hint_closed_caption_too_long)
{
	check (
		TextType::CLOSED_CAPTION,
		"hint_closed_caption_too_long",
		fmt::format("At least one of your closed caption lines has more than {} characters.  It is advisable to make each line {} characters at most in length.", MAX_CLOSED_CAPTION_LENGTH, MAX_CLOSED_CAPTION_LENGTH)
	      );
}


BOOST_AUTO_TEST_CASE (hint_many_closed_caption_lines)
{
	check (
		TextType::CLOSED_CAPTION,
		"hint_many_closed_caption_lines",
		fmt::format("Some of your closed captions span more than {} lines, so they will be truncated.", MAX_CLOSED_CAPTION_LINES)
	      );
}


BOOST_AUTO_TEST_CASE (hint_subtitle_too_early)
{
	check (
		TextType::OPEN_SUBTITLE,
		"hint_subtitle_too_early",
		string("It is advisable to put your first subtitle at least 4 seconds after the start of the DCP to make sure it is seen.")
		);
}


BOOST_AUTO_TEST_CASE (hint_short_subtitles)
{
	check (
		TextType::OPEN_SUBTITLE,
		"hint_short_subtitles",
		string("At least one of your subtitles lasts less than 15 frames.  It is advisable to make each subtitle at least 15 frames long.")
		);
}


BOOST_AUTO_TEST_CASE (hint_subtitles_too_close)
{
	check (
		TextType::OPEN_SUBTITLE,
		"hint_subtitles_too_close",
		string("At least one of your subtitles starts less than 2 frames after the previous one.  It is advisable to make the gap between subtitles at least 2 frames.")
	      );
}


BOOST_AUTO_TEST_CASE (hint_many_subtitle_lines)
{
	check (
		TextType::OPEN_SUBTITLE,
		"hint_many_subtitle_lines",
		string("At least one of your subtitles has more than 3 lines.  It is advisable to use no more than 3 lines.")
	      );
}


BOOST_AUTO_TEST_CASE(hint_many_subtitle_lines2)
{
	check(TextType::OPEN_SUBTITLE, "hint_many_subtitle_lines2");
}


BOOST_AUTO_TEST_CASE (hint_subtitle_too_long)
{
	check (
		TextType::OPEN_SUBTITLE,
		"hint_subtitle_too_long",
		string("At least one of your subtitle lines has more than 52 characters.  It is recommended to make each line 52 characters at most in length.")
	      );
}


BOOST_AUTO_TEST_CASE (hint_subtitle_much_too_long)
{
	check (
		TextType::OPEN_SUBTITLE,
		"hint_subtitle_much_too_long",
		string("At least one of your subtitle lines has more than 79 characters.  You should make each line 79 characters at most in length.")
	      );
}


BOOST_AUTO_TEST_CASE (hint_subtitle_mxf_too_big)
{
	string const name = "hint_subtitle_mxf_too_big";

	auto film = new_test_film(name);
	film->set_audio_channels(8);

	for (int i = 0; i < 4; ++i) {
		dcp::File fake_font("build/test/hint_subtitle_mxf_too_big.ttf", "w");
		for (int i = 0; i < 512; ++i) {
			std::vector<uint8_t> rubbish(65536);
			fake_font.write(rubbish.data(), 1, rubbish.size());
		}
		fake_font.close();

		auto content = content_factory(fmt::format("test/data/{}{}.xml", name, i))[0];
		content->text[0]->set_type(TextType::OPEN_SUBTITLE);
		content->text[0]->set_language(dcp::LanguageTag("en-US"));
		film->examine_and_add_content({content});
		BOOST_REQUIRE (!wait_for_jobs());
		auto const font = content->text[0]->get_font(fmt::format("font_{}", i));
		BOOST_REQUIRE(font);
		font->set_file("build/test/hint_subtitle_mxf_too_big.ttf");
	}

	auto hints = get_hints (film);

	BOOST_REQUIRE_EQUAL (hints.size(), 1U);
	BOOST_CHECK_EQUAL (
		hints[0],
		"At least one of your subtitle files is larger than " MAX_TEXT_MXF_SIZE_TEXT " in total.  "
		"The largest file is 134MB.  You should divide the DCP into shorter reels."
		);
}


BOOST_AUTO_TEST_CASE (hint_closed_caption_xml_too_big)
{
	string const name = "hint_closed_caption_xml_too_big";

	auto film = new_test_film(name);
	film->set_audio_channels(8);

	dcp::File ccap(fmt::format("build/test/{}.srt", name), "w");
	BOOST_REQUIRE (ccap);
	for (int i = 0; i < 2048; ++i) {
		fprintf(ccap.get(), "%d\n", i + 1);
		int second = i * 2;
		int minute = second % 60;
		fprintf(ccap.get(), "00:%02d:%02d,000 --> 00:%02d:%02d,000\n", minute, second, minute, second + 1);
		fprintf(ccap.get(), "Here are some closed captions.\n\n");
	}
	ccap.close();

	auto content = content_factory("build/test/" + name + ".srt")[0];
	content->text.front()->set_type (TextType::CLOSED_CAPTION);
	content->text.front()->set_language (dcp::LanguageTag("en-US"));
	content->text.front()->set_dcp_track(DCPTextTrack("English", dcp::LanguageTag("en-US")));
	film->examine_and_add_content({content});
	BOOST_REQUIRE (!wait_for_jobs());
	auto hints = get_hints (film);

	BOOST_REQUIRE_EQUAL (hints.size(), 1U);
	BOOST_CHECK_EQUAL (
		hints[0],
		"At least one of your closed caption files' XML part is larger than " MAX_CLOSED_CAPTION_XML_SIZE_TEXT ".  "
		"The largest XML part is 482KB.  You should divide the DCP into shorter reels."
		);
}


BOOST_AUTO_TEST_CASE (hints_destroyed_while_running)
{
	auto film = new_test_film("hints_destroyed_while_running");
	auto content = content_factory(TestPaths::private_data() / "boon_telly.mkv");
	film->examine_and_add_content({content});
	BOOST_REQUIRE (!wait_for_jobs());

	auto hints = make_shared<Hints>(film);
	hints->start ();
	dcpomatic_sleep_seconds (1);
	hints.reset ();
	dcpomatic_sleep_seconds (1);
}


BOOST_AUTO_TEST_CASE (hints_audio_with_no_language)
{
	auto content = content_factory("test/data/sine_440.wav")[0];
	auto film = new_test_film("hints_audio_with_no_language", { content });
	film->set_audio_channels(8);
	content->audio->set_gain (-6);

	auto hints = get_hints (film);
	BOOST_REQUIRE_EQUAL (hints.size(), 1U);
	BOOST_CHECK_EQUAL (
		hints[0],
		"Some of your content has audio but you have not set the audio language.  It is advisable to set the audio language "
		"in the \"DCP\" tab unless your audio has no spoken parts."
		);
}


BOOST_AUTO_TEST_CASE (hints_certificate_validity)
{
	ConfigRestorer cr;

	Config::instance()->set_signer_chain(make_shared<dcp::CertificateChain>(openssl_path(), 40 * 365));

	auto film = new_test_film("hints_certificate_validity");
	film->set_audio_channels(8);
	auto hints = get_hints (film);
	BOOST_REQUIRE_EQUAL (hints.size(), 1U);
	BOOST_CHECK_EQUAL (
		hints[0],
		"The certificate chain that DCP-o-matic uses for signing DCPs and KDMs has a validity period "
		"that is too long.  This will cause problems playing back DCPs on some systems. "
		"It is advisable to re-create the signing certificate chain by clicking the "
		"\"Re-make certificates and key...\" button in the Keys page of Preferences."
		);
}


BOOST_AUTO_TEST_CASE(hints_mpeg2)
{
	auto film = new_test_film("hints_certificate_validity");
	film->set_video_encoding(VideoEncoding::MPEG2);
	film->set_audio_channels(8);
	auto hints = get_hints(film);
	BOOST_REQUIRE_EQUAL(hints.size(), 1U);
	BOOST_CHECK_EQUAL(
		hints[0],
		"The vast majority of cinemas in Europe, Australasia and North America expect DCPs "
		"encoded with JPEG2000 rather than MPEG2.  Make sure that your cinema really wants an old-style MPEG2 DCP."
		);
}


BOOST_AUTO_TEST_CASE(hints_120fps)
{
	auto content = content_factory("test/data/numbered_120.mp4");
	auto film = new_test_film("hints_120fps", content);
	auto hints = get_hints(film);
	for (auto hint: hints) {
		BOOST_CHECK(hint.find("There is a large difference between the frame rate of your DCP and that of some of your content.") == std::string::npos);
	}
}


BOOST_AUTO_TEST_CASE(hints_ccap_not_too_many_lines_xml)
{
	auto content = content_factory(TestPaths::private_data() / "ccap_not_too_many_lines.xml")[0];
	auto film = new_test_film("hints_ccap_not_too_many_lines", { content });
	content->text[0]->set_type(TextType::CLOSED_CAPTION);
	auto hints = get_hints(film);

	BOOST_CHECK(
		std::none_of(hints.begin(), hints.end(), [](string const& hint) {
			return hint.find("Some of your closed captions span more than 3 lines") != std::string::npos;
		})
	);
}


BOOST_AUTO_TEST_CASE(hints_ccap_too_many_lines_xml)
{
	auto content = content_factory(TestPaths::private_data() / "ccap_too_many_lines.xml")[0];
	auto film = new_test_film("hints_ccap_too_many_lines", { content });
	content->text[0]->set_type(TextType::CLOSED_CAPTION);
	auto hints = get_hints(film);
	BOOST_CHECK(
		std::any_of(hints.begin(), hints.end(), [](string const& hint) {
			return hint.find("Some of your closed captions span more than 3 lines") != std::string::npos;
		})
	);
}


BOOST_AUTO_TEST_CASE(hints_many_png_subs)
{
	auto content = content_factory(TestPaths::private_data() / "twi.mkv")[0];
	auto film = new_test_film("hints_many_png_sub", { content });
	content->text[0]->set_use(true);
	content->text[0]->set_type(TextType::OPEN_SUBTITLE);
	auto hints = get_hints(film);
	BOOST_CHECK(
		std::any_of(hints.begin(), hints.end(), [](string const& hint) {
			return hint.find("At least one reel contains too may image (PNG) subtitles") != std::string::npos;
		})
	);
}


/** Make a film of three 10s reels with Atmos at each of the given positions (in seconds) */
static
shared_ptr<Film>
three_reels_with_atmos(string name, vector<int> atmos_positions)
{
	vector<shared_ptr<Content>> content;
	for (int i = 0; i < 3; ++i) {
		content.push_back(content_factory("test/data/flat_red.png")[0]);
	}
	for (size_t i = 0; i < atmos_positions.size(); ++i) {
		content.push_back(content_factory("test/data/atmos_0.mxf")[0]);
	}

	auto film = new_test_film(name, content);
	for (int i = 0; i < 3; ++i) {
		content[i]->set_position(film, dcpomatic::DCPTime::from_seconds(i * 10));
	}
	for (size_t i = 0; i < atmos_positions.size(); ++i) {
		content[3 + i]->set_position(film, dcpomatic::DCPTime::from_seconds(atmos_positions[i]));
	}

	return film;
}


static
bool
has_atmos_in_some_reels_hint(vector<string> const& hints)
{
	return std::any_of(hints.begin(), hints.end(), [](string const& hint) {
		return hint.find("Some of the reels in your DCP have Atmos and some do not.") != std::string::npos;
	});
}


/** A DCP with Atmos in some reels but not others gets a hint */
BOOST_AUTO_TEST_CASE(hints_atmos_in_some_reels)
{
	auto film = three_reels_with_atmos("hints_atmos_in_some_reels", { 0, 20 });
	BOOST_REQUIRE_EQUAL(film->reels().size(), 3U);
	BOOST_CHECK(has_atmos_in_some_reels_hint(get_hints(film)));
}


/** A DCP with Atmos in every reel, or in none, does not */
BOOST_AUTO_TEST_CASE(hints_atmos_in_all_or_no_reels)
{
	auto all = three_reels_with_atmos("hints_atmos_in_all_reels", { 0, 10, 20 });
	BOOST_REQUIRE_EQUAL(all->reels().size(), 3U);
	BOOST_CHECK(!has_atmos_in_some_reels_hint(get_hints(all)));

	auto none = three_reels_with_atmos("hints_atmos_in_no_reels", {});
	BOOST_CHECK(!has_atmos_in_some_reels_hint(get_hints(none)));
}


/** A DCP added as content whose own reels have Atmos in some but not others gets the hint too, though it is
 *  one piece of content over all of them; a DCP with Atmos in every reel does not.
 */
BOOST_AUTO_TEST_CASE(hints_atmos_in_some_reels_of_a_dcp)
{
	auto some = three_reels_with_atmos("hints_atmos_in_some_reels_of_a_dcp_ov", { 0, 20 });
	make_and_verify_dcp(some);
	auto some_dcp = make_shared<DCPContent>(some->dir(some->dcp_name()));
	auto film = new_test_film("hints_atmos_in_some_reels_of_a_dcp", { some_dcp });
	BOOST_CHECK(has_atmos_in_some_reels_hint(get_hints(film)));

	auto all = three_reels_with_atmos("hints_atmos_in_all_reels_of_a_dcp_ov", { 0, 10, 20 });
	make_and_verify_dcp(all);
	auto all_dcp = make_shared<DCPContent>(all->dir(all->dcp_name()));
	auto all_film = new_test_film("hints_atmos_in_all_reels_of_a_dcp", { all_dcp });
	BOOST_CHECK(!has_atmos_in_some_reels_hint(get_hints(all_film)));
	/* Nothing is written to the metadata when all the reels have Atmos */
	all_film->write_metadata();
	BOOST_CHECK(dcp::file_to_string(all_film->file("metadata.xml")).find("ReelAtmos") == string::npos);

	/* Which reels have Atmos is kept in the metadata */
	film->write_metadata();
	auto reloaded = make_shared<Film>(film->directory().get());
	reloaded->read_metadata();
	BOOST_CHECK(has_atmos_in_some_reels_hint(get_hints(reloaded)));

	/* Only the reels that are left after trimming count.  The DCP's reels are 0-10 s (Atmos), 10-20 s (none)
	 * and 20-30 s (Atmos).
	 */
	auto check_trim = [&film, &some_dcp](int start, int end, bool hint) {
		some_dcp->set_trim_start(film, dcpomatic::ContentTime::from_seconds(start));
		some_dcp->set_trim_end(dcpomatic::ContentTime::from_seconds(end));
		BOOST_CHECK_MESSAGE(has_atmos_in_some_reels_hint(get_hints(film)) == hint, "trim " << start << " " << end);
	};
	check_trim(0, 20, false);   /* only the first reel, with Atmos */
	check_trim(10, 10, false);  /* only the middle reel, with none */
	check_trim(10, 0, true);    /* the last two reels, one with and one without */
	check_trim(0, 0, true);     /* all of them again */
}


BOOST_AUTO_TEST_SUITE_END();
