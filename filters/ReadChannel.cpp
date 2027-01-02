/*
This file is part of EqualizerAPO, a system-wide equalizer.
Copyright (C) 2014  Jonas Thedering

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program; if not, write to the Free Software Foundation, Inc.,
51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#include "stdafx.h"
#include <algorithm>
#include "ChannelCommand.h"
#include "ChannelFilter.h"
#include "filters/ConfigReaders.h"

using std::vector;
using std::wstring;

LineOutcome config::readChannel(ChannelLine& line)
{
	ChannelCommand cmd;
	if (!ChannelCommand::parse(line.command, line.parameters, cmd))
		return LineOutcome::notMine();

	if (cmd.channels.empty())
		return LineOutcome::malformed(L"expected at least one channel name or number");

	line.selectsAll = std::find(cmd.channels.begin(), cmd.channels.end(), L"ALL") != cmd.channels.end();
	return LineOutcome::produced(singleFilter(makeFilter<ChannelFilter>(cmd.channels)));
}
