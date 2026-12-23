/*
    Copyright (C) 2012-2021 Carl Hetherington <cth@carlh.net>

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


#include "job.h"


class Content;
class Film;


class ExamineContentJob : public Job
{
public:
	/** @param film Film that the content is already in, if there is one.  Examination throws away the
	 *  content's audio mapping and the length of still images, so in this case they need to be set up again.
	 */
	ExamineContentJob(std::vector<std::shared_ptr<Content>> content, bool tolerant, std::weak_ptr<const Film> film = {});
	~ExamineContentJob();

	std::string name() const override;
	std::string json_name() const override;
	void run() override;

	std::vector<std::shared_ptr<Content>> content() const {
		return _content;
	}

private:
	std::vector<std::shared_ptr<Content>> _content;

	bool _tolerant;
	std::weak_ptr<const Film> _film;
};
