/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include <algorithm>
#include <vector>

#include "engine/FilterEngine.h"
#include "filters/ConfigReaders.h"
#include "NewChannelCommand.h"
#include "NewChannelFilter.h"

using std::find;
using std::vector;
using std::wstring;

LineOutcome config::readNewChannel(ConfigLine& line)
{
	NewChannelCommand cmd;
	if (!NewChannelCommand::parse(line.command, line.parameters, cmd))
		return LineOutcome::notMine();

	if (cmd.names.empty())
		return LineOutcome::malformed(L"expected at least one channel name, as in \"NewChannel: VC\"");

	const wstring problem = NewChannelCommand::validate(cmd.names, line.engine.deviceChannelNames());
	if (!problem.empty())
		return LineOutcome::malformed(problem);

	vector<wstring> alreadyDeclared;
	const vector<wstring>& channelNames = line.engine.loadingChannelNames();
	for (const wstring& name : cmd.names)
	{
		if (find(channelNames.cbegin(), channelNames.cend(), name) != channelNames.cend())
			alreadyDeclared.push_back(name);
	}

	return LineOutcome::produced(singleFilter(makeFilter<NewChannelFilter>(cmd.names, alreadyDeclared)));
}
