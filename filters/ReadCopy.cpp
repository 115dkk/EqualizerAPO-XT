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

#include "runtime/memory/AlignedMemory.h"
#include "services/logging/Logging.h"
#include "audio/ChannelLayout.h"
#include "engine/FilterEngine.h"
#include "CopyCommand.h"
#include "CopyFilter.h"
#include "filters/ConfigReaders.h"

using std::find;
using std::vector;
using std::wstring;

LineOutcome config::readCopy(ChannelLine& line)
{
	if (line.command == L"Copy")
	{
		vector<Assignment> assignments = parseCopyAssignments(line.parameters, line.engine != nullptr);

		if (assignments.empty())
			return LineOutcome::malformed(L"expected at least one assignment, as in \"L=R\" or \"L=0.5*L+0.5*R\"");

		ConfigRefusal refusal = ConfigRefusal::Other;
		for (Assignment& assignment : assignments)
		{
			auto& sourceSum = assignment.sourceSum;
			sourceSum.erase(std::remove_if(sourceSum.begin(), sourceSum.end(),
				[&](const Assignment::Summand& summand) {
					if (summand.channel.empty()
						|| ChannelLayout::getChannelIndex(summand.channel, line.names, true) != -1)
						return false;
					if (line.engine && refusal == ConfigRefusal::Other)
					{
						refusal = ConfigRefusal::UnknownCopySource;
						line.engine->reportParseError(line.command, L"Copy source channel " + summand.channel
							+ L" does not exist here", refusal);
					}
					return true;
				}), sourceSum.end());
		}

		return LineOutcome::produced(singleFilter(makeFilter<CopyFilter>(assignments)), refusal);
	}

	return LineOutcome::notMine();
}
