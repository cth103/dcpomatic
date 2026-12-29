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


/** @file  test/dcdm_leader_test.cc
 *  @brief Check the head leader and the sync pops of a DCDM reel.
 *  @ingroup feature
 */


#include "lib/dcdm_leader.h"
#include <dcp/openjpeg_image.h>
#include <boost/test/unit_test.hpp>
#include <algorithm>


BOOST_AUTO_TEST_CASE(dcdm_leader_lengths_test)
{
	BOOST_CHECK_EQUAL(dcdm_leader_frames(24), 192);
	BOOST_CHECK_EQUAL(dcdm_sync_frame(24), 144);
	BOOST_CHECK_EQUAL(dcdm_tail_frames(24), 49);
	BOOST_CHECK_EQUAL(dcdm_leader_frames(60), 480);
	BOOST_CHECK_EQUAL(dcdm_sync_frame(60), 360);
	BOOST_CHECK_EQUAL(dcdm_tail_frames(60), 121);
}


/** The two-pop is one frame of 1kHz 2 seconds before the first frame of action, and nothing else sounds */
BOOST_AUTO_TEST_CASE(dcdm_leader_pops_test)
{
	for (int const rate: { 24, 25, 48 }) {
		int const samples_per_frame = 48000 / rate;

		auto const head = dcdm_leader_audio(rate, 48000);
		BOOST_REQUIRE_EQUAL(head.size(), static_cast<size_t>(dcdm_leader_frames(rate) * samples_per_frame));
		auto const sync_start = static_cast<size_t>(dcdm_sync_frame(rate) * samples_per_frame);
		for (size_t i = 0; i < head.size(); ++i) {
			bool const in_pop = i >= sync_start && i < sync_start + static_cast<size_t>(samples_per_frame);
			BOOST_REQUIRE_MESSAGE(in_pop || head[i] == 0.0f, "rate " << rate << " sample " << i);
		}
		BOOST_CHECK_CLOSE(*std::max_element(head.begin(), head.end()), 0.1f, 1);
		/* The first frame of action is 2 seconds after the start of the pop */
		BOOST_CHECK_EQUAL(head.size() - sync_start, static_cast<size_t>(2 * rate * samples_per_frame));

		auto const tail = dcdm_tail_audio(rate, 48000);
		BOOST_REQUIRE_EQUAL(tail.size(), static_cast<size_t>(dcdm_tail_frames(rate) * samples_per_frame));
		/* The last frame of action starts 2 seconds before the tail pop, and lasts one frame */
		auto const pop_start = static_cast<size_t>((2 * rate - 1) * samples_per_frame);
		for (size_t i = 0; i < tail.size(); ++i) {
			bool const in_pop = i >= pop_start && i < pop_start + static_cast<size_t>(samples_per_frame);
			BOOST_REQUIRE_MESSAGE(in_pop || tail[i] == 0.0f, "rate " << rate << " tail sample " << i);
		}
		BOOST_CHECK_CLOSE(*std::max_element(tail.begin(), tail.end()), 0.1f, 1);
		/* The sound ends one frame after the tail pop */
		BOOST_CHECK_EQUAL(tail.size() - pop_start, static_cast<size_t>(2 * samples_per_frame));
	}
}


BOOST_AUTO_TEST_CASE(dcdm_leader_pictures_test)
{
	dcp::Size const size(480, 270);
	auto const sum = [&](int frame) {
		auto image = dcdm_leader_picture(frame, 24, size);
		BOOST_REQUIRE(image->size() == size);
		int64_t total = 0;
		for (int c = 0; c < 3; ++c) {
			for (int i = 0; i < size.width * size.height; ++i) {
				total += image->data(c)[i];
			}
		}
		return total;
	};

	/* The start card, a countdown frame and the sync frame show something; the frames after the sync are black */
	BOOST_CHECK(sum(0) > 0);
	BOOST_CHECK(sum(30) > 0);
	BOOST_CHECK(sum(dcdm_sync_frame(24)) > sum(30));
	BOOST_CHECK_EQUAL(sum(dcdm_sync_frame(24) + 1), 0);
	BOOST_CHECK_EQUAL(sum(dcdm_leader_frames(24) - 1), 0);
	/* A countdown frame differs from the next, so a missing frame would show */
	BOOST_CHECK(sum(30) != sum(31));
}
