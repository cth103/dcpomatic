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


#include "dcpomatic_assert.h"
#include "gpu_library.h"


std::string gpu_library_to_string(GPULibrary library)
{
	switch (library) {
	case GPULibrary::GAIL:
		return "gail";
	case GPULibrary::GROK:
		return "grok";
	case GPULibrary::METAL:
		return "metal";
	}

	DCPOMATIC_ASSERT(false);
}


GPULibrary string_to_gpu_library(std::string library)
{
	if (library == "gail") {
		return GPULibrary::GAIL;
	} else if (library == "grok") {
		return GPULibrary::GROK;
	} else if (library == "metal") {
		return GPULibrary::METAL;
	}

	DCPOMATIC_ASSERT(false);
	return GPULibrary::GAIL;
}

