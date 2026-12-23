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


/** @file  src/lib/dcdm_cli.h
 *  @brief The options of dcpomatic2_cli that check and arrange DCDMs that are already made.
 */


#ifndef DCPOMATIC_DCDM_CLI_H
#define DCPOMATIC_DCDM_CLI_H


#include <boost/filesystem.hpp>
#include <boost/optional.hpp>
#include <functional>
#include <string>


class DCDMCLI
{
public:
	/** getopt_long() values, out of the range of the characters that encode_cli() uses */
	enum Option
	{
		VERIFY = 1000,
		MANIFEST,
		WRITE_MANIFEST,
		ADD_VERSION,
		BASE,
		AUXILIARY,
		VERSION_NAME,
		LINK_PICTURES
	};

	static void help(std::function<void (std::string)> out);

	/** Take an option from getopt_long(); one that is not ours is ignored */
	void set(int option, char const* argument);

	/** @return true if we were asked to do something */
	bool wanted() const;

	/** Do what was asked.
	 *  @return error, or none.
	 */
	boost::optional<std::string> run(std::function<void (std::string)> out) const;

private:
	boost::optional<std::string> verify(std::function<void (std::string)> out) const;

	boost::optional<boost::filesystem::path> _verify;
	boost::optional<boost::filesystem::path> _manifest;
	boost::optional<boost::filesystem::path> _write_manifest;
	boost::optional<boost::filesystem::path> _add_version;
	boost::optional<boost::filesystem::path> _base;
	boost::optional<boost::filesystem::path> _auxiliary;
	boost::optional<std::string> _version_name;
	boost::optional<boost::filesystem::path> _link_pictures;
};


#endif
