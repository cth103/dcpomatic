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


/** @file  test/reexamine_test.cc
 *  @brief Check that content which is already in a film keeps working after it is examined again.
 *  @ingroup feature
 */


#include "lib/audio_content.h"
#include "lib/check_content_job.h"
#include "lib/content_factory.h"
#include "lib/dcp_content.h"
#include "lib/film.h"
#include "lib/job_manager.h"
#include "lib/make_dcp.h"
#include "lib/video_content.h"
#include "test.h"
#include <boost/test/unit_test.hpp>


using std::make_shared;
using std::shared_ptr;
using std::string;


/** Pretend that a file has been changed, then do what we do when a project is loaded,
 *  which is to re-examine any changed content.
 *  @return the number of times the audio streams of the content were signalled as changed meanwhile.
 */
static
int
touch_and_reexamine(shared_ptr<Film> film, boost::filesystem::path file)
{
	/* Moving the modification time back by 100 seconds makes the file look changed */
	boost::filesystem::last_write_time(file, boost::filesystem::last_write_time(file) - 100);
	BOOST_REQUIRE(film->content()[0]->changed());

	int signalled = 0;
	auto connection = film->content()[0]->Change.connect([&signalled](ChangeType type, int property, bool) {
		if (type == ChangeType::DONE && property == AudioContentProperty::STREAMS) {
			++signalled;
		}
	});
	JobManager::instance()->add(make_shared<CheckContentJob>(film));
	BOOST_REQUIRE(!wait_for_jobs());
	BOOST_REQUIRE(!film->content()[0]->changed());
	connection.disconnect();
	return signalled;
}


/** @return a new film holding a copy of @p source, saved as @p name in the film's folder, once it has been examined */
static
shared_ptr<Film>
film_with_copied_file(string name, boost::filesystem::path source, boost::filesystem::path name_in_film)
{
	auto const file = boost::filesystem::path("build/test") / name / name_in_film;
	boost::filesystem::copy_file(source, file);
	auto film = new_test_film(name);
	film->examine_and_add_content(content_factory(file));
	BOOST_REQUIRE(!wait_for_jobs());
	return film;
}


BOOST_AUTO_TEST_CASE(reexamine_ffmpeg_test)
{
	string const name = "reexamine_ffmpeg_test";
	auto film = film_with_copied_file(name, "test/data/red_24_with_sine.mp4", "sine.mp4");

	auto const mapped = film->mapped_audio_channels();
	BOOST_REQUIRE(!mapped.empty());

	auto const signalled = touch_and_reexamine(film, boost::filesystem::path("build/test") / name / "sine.mp4");
	BOOST_CHECK(film->mapped_audio_channels() == mapped);
	BOOST_CHECK_GT(signalled, 0);
}


BOOST_AUTO_TEST_CASE(reexamine_dcp_test)
{
	auto source = new_test_film("reexamine_dcp_test_source", content_factory("test/data/red_24_with_sine.mp4"));
	make_dcp(source, TranscodeJob::ChangedBehaviour::IGNORE);
	BOOST_REQUIRE(!wait_for_jobs());

	auto const dir = source->dir(source->dcp_name());
	auto film = new_test_film("reexamine_dcp_test", { make_shared<DCPContent>(dir) });

	auto const mapped = film->mapped_audio_channels();
	BOOST_REQUIRE(!mapped.empty());
	auto const isdcf_name = film->isdcf_name(false);

	auto const signalled = touch_and_reexamine(film, find_file(dir, "cpl_"));
	BOOST_CHECK(film->mapped_audio_channels() == mapped);
	BOOST_CHECK_EQUAL(film->isdcf_name(false), isdcf_name);
	BOOST_CHECK_GT(signalled, 0);
}


BOOST_AUTO_TEST_CASE(reexamine_still_test)
{
	string const name = "reexamine_still_test";
	auto film = film_with_copied_file(name, "test/data/flat_red.png", "still.png");

	auto const length = film->content()[0]->video->length();
	BOOST_REQUIRE(length > 1);

	auto const signalled = touch_and_reexamine(film, boost::filesystem::path("build/test") / name / "still.png");
	BOOST_CHECK_EQUAL(film->content()[0]->video->length(), length);
	BOOST_CHECK_GT(signalled, 0);
}


/** Content examined by the player (without a film) gets its audio mapping set up again by
 *  reset_after_examine(), which must also tell the listeners about it.
 */
BOOST_AUTO_TEST_CASE(reexamine_reset_after_examine_test)
{
	auto source = new_test_film("reexamine_reset_after_examine_test_source", content_factory("test/data/red_24_with_sine.mp4"));
	make_dcp(source, TranscodeJob::ChangedBehaviour::IGNORE);
	BOOST_REQUIRE(!wait_for_jobs());

	auto dcp = make_shared<DCPContent>(source->dir(source->dcp_name()));
	auto film = new_test_film("reexamine_reset_after_examine_test", { dcp });
	auto const mapped = film->mapped_audio_channels();
	BOOST_REQUIRE(!mapped.empty());

	dcp->examine({}, true);

	int signalled = 0;
	auto connection = dcp->Change.connect([&signalled](ChangeType type, int property, bool) {
		if (type == ChangeType::DONE && property == AudioContentProperty::STREAMS) {
			++signalled;
		}
	});
	dcp->reset_after_examine(film);
	connection.disconnect();

	BOOST_CHECK(film->mapped_audio_channels() == mapped);
	BOOST_CHECK_GT(signalled, 0);
}
