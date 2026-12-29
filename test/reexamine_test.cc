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
#include "lib/transcode_job.h"
#include "lib/video_content.h"
#include "test.h"
#include <boost/test/unit_test.hpp>


using std::make_shared;
using std::shared_ptr;
using std::string;


/** Pretend that a file has been changed, then do what we do when a project is loaded,
 *  which is to re-examine any changed content.
 */
static
void
touch_and_reexamine(shared_ptr<Film> film, boost::filesystem::path file)
{
	/* Moving the modification time back by 100 seconds makes the file look changed */
	boost::filesystem::last_write_time(file, boost::filesystem::last_write_time(file) - 100);
	BOOST_REQUIRE(film->content()[0]->changed());

	JobManager::instance()->add(make_shared<CheckContentJob>(film));
	BOOST_REQUIRE(!wait_for_jobs());
	BOOST_REQUIRE(!film->content()[0]->changed());
}


/** @return the path of a file that a test film called @p name holds as @p name_in_film */
static
boost::filesystem::path
test_file_path(string name, boost::filesystem::path name_in_film)
{
	return boost::filesystem::path("build/test") / name / name_in_film;
}


/** @return a new film holding a copy of @p source, saved as @p name_in_film, once it has been examined */
static
shared_ptr<Film>
film_with_copied_file(string name, boost::filesystem::path source, boost::filesystem::path name_in_film)
{
	auto film = new_test_film(name);
	auto const file = test_file_path(name, name_in_film);
	boost::filesystem::copy_file(source, file);
	film->examine_and_add_content(content_factory(file));
	BOOST_REQUIRE(!wait_for_jobs());
	return film;
}


/** @return a film whose DCP is made from red_24_with_sine.mp4, so that a DCP can be examined from it */
static
shared_ptr<Film>
film_with_dcp(string name)
{
	auto film = new_test_film(name, content_factory("test/data/red_24_with_sine.mp4"));
	make_dcp(film, TranscodeJob::ChangedBehaviour::IGNORE);
	BOOST_REQUIRE(!wait_for_jobs());
	return film;
}


/** @return the DCP made by film_with_dcp(), as content */
static
shared_ptr<DCPContent>
dcp_content_of(shared_ptr<Film> film)
{
	return make_shared<DCPContent>(film->dir(film->dcp_name()));
}


BOOST_AUTO_TEST_CASE(reexamine_ffmpeg_test)
{
	string const name = "reexamine_ffmpeg_test";
	auto film = film_with_copied_file(name, "test/data/red_24_with_sine.mp4", "sine.mp4");

	auto const mapped = film->mapped_audio_channels();
	BOOST_REQUIRE(!mapped.empty());

	touch_and_reexamine(film, test_file_path(name, "sine.mp4"));
	BOOST_CHECK(film->mapped_audio_channels() == mapped);
}


BOOST_AUTO_TEST_CASE(reexamine_dcp_test)
{
	auto source = film_with_dcp("reexamine_dcp_test_source");
	auto const dir = source->dir(source->dcp_name());
	auto film = new_test_film("reexamine_dcp_test", { dcp_content_of(source) });

	auto const mapped = film->mapped_audio_channels();
	BOOST_REQUIRE(!mapped.empty());
	auto const isdcf_name = film->isdcf_name(false);

	touch_and_reexamine(film, find_file(dir, "cpl_"));
	BOOST_CHECK(film->mapped_audio_channels() == mapped);
	BOOST_CHECK_EQUAL(film->isdcf_name(false), isdcf_name);
}


BOOST_AUTO_TEST_CASE(reexamine_still_test)
{
	string const name = "reexamine_still_test";
	auto film = film_with_copied_file(name, "test/data/flat_red.png", "still.png");

	auto const length = film->content()[0]->video->length();
	BOOST_REQUIRE(length > 1);

	touch_and_reexamine(film, test_file_path(name, "still.png"));
	BOOST_CHECK_EQUAL(film->content()[0]->video->length(), length);
}


/** Content examined by the player, with the film it is in, gets its audio mapping set up again by
 *  reset_after_examine(), which must also tell the listeners about it.  The connection is made after
 *  examine(), so only the signal from reset_after_examine() is counted.
 */
BOOST_AUTO_TEST_CASE(reexamine_reset_after_examine_test)
{
	auto source = film_with_dcp("reexamine_reset_after_examine_test_source");
	auto dcp = dcp_content_of(source);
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
