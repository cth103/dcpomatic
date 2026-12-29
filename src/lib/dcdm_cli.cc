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


#include "dcdm_auxiliary.h"
#include "dcdm_cli.h"
#include "dcdm_verify.h"
#include <fmt/format.h>
#include <stdexcept>


using std::function;
using std::string;
using boost::optional;


void
DCDMCLI::help(function<void (string)> out)
{
	out("      --verify-dcdm <folder>        check a DCDM (pictures, sound, Atmos, text) or, if it has AUXILIAR_INFO.txt, a DCDM\n");
	out("                                      auxiliary folder; add --dcdm-manifest <file> to check its SHA-256 manifest too\n");
	out("      --write-dcdm-manifest <folder> write the SHA-256 manifest of a DCDM or auxiliary folder to --dcdm-manifest\n");
	out("      --add-dcdm-version <folder>   move a DCDM export of another version of a DCDM's picture into the auxiliary folder,\n");
	out("                                      keeping only the files the DCDM and the folder do not have; needs --dcdm-base,\n");
	out("                                      --dcdm-auxiliary and --dcdm-version-name\n");
	out("      --link-dcdm-pictures <folder> replace the pictures of this DCDM that are the --dcdm-base DCDM's by hard links\n");
}


void
DCDMCLI::set(int option, char const* argument)
{
	switch (option) {
	case VERIFY:
		_verify = argument;
		break;
	case MANIFEST:
		_manifest = argument;
		break;
	case WRITE_MANIFEST:
		_write_manifest = argument;
		break;
	case ADD_VERSION:
		_add_version = argument;
		break;
	case BASE:
		_base = argument;
		break;
	case AUXILIARY:
		_auxiliary = argument;
		break;
	case VERSION_NAME:
		_version_name = argument;
		break;
	case LINK_PICTURES:
		_link_pictures = argument;
		break;
	}
}


bool
DCDMCLI::wanted() const
{
	return _verify || _write_manifest || _add_version || _link_pictures;
}


optional<string>
DCDMCLI::verify(function<void (string)> out) const
{
	auto const result = dcdm_verify_folder(*_verify, _manifest);
	for (auto const& problem: result.problems) {
		out(fmt::format("{}\n", problem));
	}
	if (!result.ok()) {
		return fmt::format("{}: {} problem(s) in {} files checked\n", _verify->string(), result.problems.size(), result.files_checked);
	}
	out(fmt::format("{}: OK, {} files checked\n", _verify->string(), result.files_checked));
	return {};
}


optional<string>
DCDMCLI::run(function<void (string)> out) const
{
	if (static_cast<bool>(_verify) + static_cast<bool>(_write_manifest) + static_cast<bool>(_add_version) + static_cast<bool>(_link_pictures) > 1) {
		return string{"Use only one of --verify-dcdm, --write-dcdm-manifest, --add-dcdm-version and --link-dcdm-pictures\n"};
	}
	if (_write_manifest && !_manifest) {
		return string{"--write-dcdm-manifest needs --dcdm-manifest, the file to write\n"};
	}
	if (_add_version && (!_base || !_auxiliary || !_version_name)) {
		return string{"--add-dcdm-version needs --dcdm-base, --dcdm-auxiliary and --dcdm-version-name\n"};
	}
	if (_link_pictures && !_base) {
		return string{"--link-dcdm-pictures needs --dcdm-base\n"};
	}

	try {
		if (_verify) {
			return verify(out);
		} else if (_write_manifest) {
			dcdm_write_manifest(*_write_manifest, *_manifest);
			out(fmt::format("Manifest {} written\n", _manifest->string()));
		} else if (_add_version) {
			dcdm_add_version(*_base, *_add_version, *_auxiliary, *_version_name);
			out(fmt::format("Version {} added to {}\n", *_version_name, _auxiliary->string()));
		} else if (_link_pictures) {
			out(fmt::format("{} pictures are now shared with {}\n", dcdm_link_identical_pictures(*_base, *_link_pictures), _base->string()));
		}
	} catch (std::exception& e) {
		return fmt::format("{}\n", e.what());
	}

	return {};
}
