/*
    Copyright (C) 2024 Carl Hetherington <cth@carlh.net>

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


#include "lib/audio_buffers.h"
#include "lib/audio_content.h"
#include "lib/audio_decoder.h"
#include "lib/audio_mapping.h"
#include "lib/constants.h"
#include "lib/content_factory.h"
#include "lib/dcp_content.h"
#include "lib/dcp_decoder.h"
#include "lib/dcp_examiner.h"
#include "lib/film.h"
#include "lib/ffmpeg_content.h"
#include "lib/ratio.h"
#include "lib/video_decoder.h"
#include "test.h"
#include <dcp/atmos_asset.h>
#include <dcp/cpl.h>
#include <dcp/dcp.h>
#include <dcp/reel.h>
#include <dcp/reel_atmos_asset.h>
#include <dcp/reel_markers_asset.h>
#include <dcp/reel_picture_asset.h>
#include <dcp/reel_sound_asset.h>
#include <dcp/types.h>
#include <boost/test/unit_test.hpp>
#include <list>
#include <set>


using std::make_shared;
using std::shared_ptr;
using std::string;
using std::vector;


BOOST_AUTO_TEST_CASE(check_examine_vfs)
{
	auto image = content_factory("test/data/scope_red.png")[0];
	auto ov = new_test_film("check_examine_vfs_ov", { image });
	ov->set_container(Ratio::from_id("239"));
	make_and_verify_dcp(ov);

	auto ov_dcp = make_shared<DCPContent>(ov->dir(ov->dcp_name()));
	auto second_reel = content_factory("test/data/scope_red.png")[0];
	auto vf = new_test_film("check_examine_vfs_vf", { ov_dcp, second_reel });
	vf->set_container(Ratio::from_id("239"));
	vf->set_reel_type(ReelType::BY_VIDEO_CONTENT);
	ov_dcp->set_reference_video(true);
	make_and_verify_dcp(vf, { dcp::VerificationNote::Code::EXTERNAL_ASSET }, false);

	auto vf_dcp = make_shared<DCPContent>(vf->dir(vf->dcp_name()));
	DCPExaminer examiner(vf_dcp, false);
}



/** Unlabelled HI is mapped for an imported DCP of 8 or fewer channels, but not for one of more */
BOOST_AUTO_TEST_CASE(dcp_default_mapping_channel_count_test)
{
	auto hi_mapped = [](int channels) {
		auto const name = fmt::format("dcp_default_mapping_{}_channels", channels);
		auto source = make_shared<FFmpegContent>("test/data/L.wav");
		auto ov = new_test_film(name + "_ov", { source });
		ov->set_audio_channels(channels);
		AudioMapping mapping(1, MAX_DCP_AUDIO_CHANNELS);
		mapping.set(0, dcp::Channel::CENTRE, 1);
		source->audio->set_mapping(mapping);
		make_and_verify_dcp(ov, { dcp::VerificationNote::Code::MISSING_CPL_METADATA });

		auto dcp = make_shared<DCPContent>(ov->dir(ov->dcp_name()));
		auto copy = new_test_film(name + "_copy", { dcp });
		auto const map = dcp->audio->stream()->mapping();
		bool mapped = false;
		for (int output = 0; output < map.output_channels(); ++output) {
			if (map.get(static_cast<int>(dcp::Channel::HI), output) > 0) {
				mapped = true;
			}
		}
		return mapped;
	};

	BOOST_CHECK(hi_mapped(8));
	BOOST_CHECK(!hi_mapped(12));
}


/** HI and VI are mapped by default for an imported DCP only if the DCP has those channels */
BOOST_AUTO_TEST_CASE(dcp_default_mapping_hi_vi_test)
{
	auto check = [](string name, vector<dcp::Channel> extra, bool hi, bool vi) {
		auto source = make_shared<FFmpegContent>("test/data/L.wav");
		auto ov = new_test_film(name + "_ov", { source });
		ov->set_audio_channels(16);
		AudioMapping mapping(1, MAX_DCP_AUDIO_CHANNELS);
		mapping.set(0, dcp::Channel::CENTRE, 1);
		for (auto channel: extra) {
			mapping.set(0, channel, 1);
		}
		source->audio->set_mapping(mapping);
		make_and_verify_dcp(ov, { dcp::VerificationNote::Code::MISSING_CPL_METADATA });

		auto dcp = make_shared<DCPContent>(ov->dir(ov->dcp_name()));
		auto copy = new_test_film(name + "_copy", { dcp });

		auto mapped = [dcp](dcp::Channel channel) {
			auto const map = dcp->audio->stream()->mapping();
			for (int output = 0; output < map.output_channels(); ++output) {
				if (map.get(static_cast<int>(channel), output) > 0) {
					return true;
				}
			}
			return false;
		};

		BOOST_CHECK_EQUAL(mapped(dcp::Channel::HI), hi);
		BOOST_CHECK_EQUAL(mapped(dcp::Channel::VI), vi);

		/* Exactly the channels that the DCP has are mapped: 5.1 and any extras */
		std::set<int> expected = { 0, 1, 2, 3, 4, 5 };
		for (auto channel: extra) {
			expected.insert(static_cast<int>(channel));
		}
		for (int channel = 0; channel < MAX_DCP_AUDIO_CHANNELS; ++channel) {
			BOOST_CHECK_MESSAGE(mapped(static_cast<dcp::Channel>(channel)) == (expected.find(channel) != expected.end()), "channel " << channel);
		}

		/* ... and so the automatic ISDCF name of the copy only has -HI and -VI if the original did */
		copy->set_audio_channels(16);
		auto const isdcf_name = copy->isdcf_name(false);
		BOOST_CHECK_EQUAL(isdcf_name.find("-HI") != string::npos, hi);
		BOOST_CHECK_EQUAL(isdcf_name.find("-VI") != string::npos, vi);
		/* The basic channels are always mapped */
		BOOST_CHECK(mapped(dcp::Channel::CENTRE));
	};

	check("dcp_default_mapping_none", {}, false, false);
	check("dcp_default_mapping_hi", { dcp::Channel::HI }, true, false);
	check("dcp_default_mapping_vi", { dcp::Channel::VI }, false, true);
	check("dcp_default_mapping_both", { dcp::Channel::HI, dcp::Channel::VI }, true, true);
	check("dcp_default_mapping_rear", { dcp::Channel::BSL, dcp::Channel::BSR }, false, false);
}


/** A reel with nothing but Atmos takes its length from the Atmos asset */
BOOST_AUTO_TEST_CASE(dcp_examiner_atmos_only_reel_test)
{
	boost::filesystem::path const dir = "build/test/dcp_examiner_atmos_only_reel_test";
	boost::filesystem::remove_all(dir);
	boost::filesystem::create_directories(dir);
	boost::filesystem::copy_file("test/data/atmos_0.mxf", dir / "atmos.mxf");

	auto asset = make_shared<dcp::AtmosAsset>(dir / "atmos.mxf");
	auto reel = make_shared<dcp::Reel>();
	reel->add(make_shared<dcp::ReelAtmosAsset>(asset, 0));
	auto cpl = make_shared<dcp::CPL>("Atmos only", dcp::ContentKind::TEST, dcp::Standard::SMPTE);
	cpl->add(reel);
	dcp::DCP dcp(dir);
	dcp.add(cpl);
	dcp.write_xml();

	DCPExaminer examiner(make_shared<DCPContent>(dir), false);
	BOOST_CHECK(examiner.has_atmos());
	BOOST_REQUIRE_EQUAL(examiner.reel_lengths().size(), 1U);
	BOOST_CHECK_EQUAL(examiner.reel_lengths().front(), asset->intrinsic_duration());
}


/** A reel with no picture is as long as its sound, even if it has markers, which end at the last one */
BOOST_AUTO_TEST_CASE(dcp_examiner_reel_with_sound_and_markers_test)
{
	auto film = new_test_film("dcp_examiner_reel_with_sound_and_markers_test", content_factory("test/data/flat_red.png"));
	make_and_verify_dcp(film);

	auto const dir = film->dir(film->dcp_name());
	dcp::DCP source(dir);
	source.read();
	BOOST_REQUIRE_EQUAL(source.cpls().size(), 1U);
	auto complete = source.cpls()[0]->reels()[0];
	auto const length = complete->duration();

	auto markers = make_shared<dcp::ReelMarkersAsset>(dcp::Fraction(24, 1));
	markers->set(dcp::Marker::FFOC, dcp::Time(0, 0, 0, 1, 24));
	auto no_picture = make_shared<dcp::Reel>();
	no_picture->add(complete->main_sound());
	no_picture->add(markers);
	auto no_sound = make_shared<dcp::Reel>();
	no_sound->add(complete->main_picture());

	auto cpl = make_shared<dcp::CPL>("Reels", dcp::ContentKind::TEST, dcp::Standard::SMPTE);
	cpl->add(no_picture);
	cpl->add(no_sound);
	cpl->add(complete);
	dcp::DCP dcp(dir);
	dcp.add(cpl);
	dcp.write_xml();

	auto content = make_shared<DCPContent>(dir);
	DCPExaminer examiner(content, false);
	BOOST_CHECK(examiner.reel_lengths() == std::list<int64_t>(3, length));
	BOOST_CHECK_EQUAL(examiner.video_length(), 3 * length);
	BOOST_CHECK_EQUAL(examiner.audio_length(), 3 * length * 2000);

	auto film2 = new_test_film("dcp_examiner_reel_with_sound_and_markers_test2", { content });
	DCPDecoder decoder(film2, content, false, false, shared_ptr<DCPDecoder>());
	int64_t audio = 0;
	decoder.audio->Data.connect([&audio](AudioStreamPtr, ContentAudio data) { audio += data.audio->frames(); });
	vector<dcpomatic::ContentTime> video;
	decoder.video->Data.connect([&video](ContentVideo data) { video.push_back(data.time); });
	while (!decoder.pass()) {}
	BOOST_CHECK_EQUAL(audio, 2 * length * 2000);
	BOOST_REQUIRE_EQUAL(video.size(), static_cast<size_t>(2 * length));
	BOOST_CHECK(video.front() == dcpomatic::ContentTime::from_frames(length, 24));
}
