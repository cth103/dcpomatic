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


#include "lib/active_text.h"
#include "lib/content_factory.h"
#include "lib/dcpomatic_log.h"
#include "lib/file_log.h"
#include "lib/player_text.h"
#include "lib/text_content.h"
#include "test.h"
#include <boost/test/unit_test.hpp>


using std::make_shared;


BOOST_AUTO_TEST_CASE(logs_when_text_might_be_truncated)
{
	/* The contents are not important, we just need a functioning TextContent */
	auto content = content_factory("test/data/15s.srt")[0];
	auto film = new_test_film("logs_when_text_might_be_truncated", { content });
	content->only_text()->set_use(true);

	ActiveText text;
	text.add_from(content->only_text(), PlayerText(), dcpomatic::DCPTime::from_seconds(4.9));

	boost::filesystem::path log = "build/test/logs_when_text_might_be_truncated.log";
	boost::system::error_code ec;
	boost::filesystem::remove(log, ec);
	LogSwitcher ls(make_shared<FileLog>(log));
	text.clear_before(dcpomatic::DCPTime::from_seconds(5.0));
	BOOST_CHECK(dcp::file_to_string(log).find("might start late") != std::string::npos);
}


BOOST_AUTO_TEST_CASE(logs_when_text_might_be_lost)
{
	/* The contents are not important, we just need a functioning TextContent */
	auto content = content_factory("test/data/15s.srt")[0];
	auto film = new_test_film("logs_when_text_might_be_lost", { content });
	content->only_text()->set_use(true);

	ActiveText text;
	text.add_from(content->only_text(), PlayerText(), dcpomatic::DCPTime::from_seconds(4.9));
	text.add_to(content->only_text(), dcpomatic::DCPTime::from_seconds(5.3));

	boost::filesystem::path log = "build/test/logs_when_text_might_be_lost.log";
	boost::system::error_code ec;
	boost::filesystem::remove(log, ec);
	LogSwitcher ls(make_shared<FileLog>(log));
	text.clear_before(dcpomatic::DCPTime::from_seconds(5.5));
	BOOST_CHECK(dcp::file_to_string(log).find("was dropped") != std::string::npos);
}


BOOST_AUTO_TEST_CASE(does_not_log_when_text_was_used)
{
	/* The contents are not important, we just need a functioning TextContent */
	auto content = content_factory("test/data/15s.srt")[0];
	auto film = new_test_film("does_not_log_when_text_was_used", { content });
	content->only_text()->set_use(true);

	ActiveText text;
	text.add_from(content->only_text(), PlayerText(), dcpomatic::DCPTime::from_seconds(4.9));
	text.add_to(content->only_text(), dcpomatic::DCPTime::from_seconds(5.3));

	text.get_burnt({dcpomatic::DCPTime::from_seconds(4.8), dcpomatic::DCPTime::from_seconds(5.5)}, true);

	boost::filesystem::path log = "build/test/does_not_log_when_text_was_used.log";
	boost::system::error_code ec;
	boost::filesystem::remove(log, ec);
	LogSwitcher ls(make_shared<FileLog>(log));
	text.clear_before(dcpomatic::DCPTime::from_seconds(5.5));
	LOG_GENERAL("Log is working");
	BOOST_CHECK(dcp::file_to_string(log).find("was dropped") == std::string::npos);
}

