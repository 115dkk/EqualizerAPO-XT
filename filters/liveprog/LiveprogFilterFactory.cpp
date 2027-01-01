/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "LiveprogFilterFactory.h"
#include "LiveprogCommand.h"
#include "LiveprogFilter.h"
#include "LiveprogScript.h"
#include "engine/FilterEngine.h"
#include "filters/FilterFactoryRegistry.h"
#include "platform/FileIo.h"
#include "services/security/ConfigFileReference.h"

REGISTER_FILTER_FACTORY(FilterFactoryPriority::Liveprog, LiveprogFilterFactory, L"Liveprog")

using std::vector;
using std::wstring;

LineOutcome LiveprogFilterFactory::createFilter(const wstring& configPath, wstring& command, wstring& parameters)
{
	LiveprogCommand cmd;
	if (!LiveprogCommand::parse(command, parameters, cmd))
		return LineOutcome::notMine();

	// The script is a file reference like an impulse response: judged by the
	// path policy and pinned before the filter holds it. The header is read
	// here so a script without an @sample section fails its own line instead
	// of loading as a silent passthrough.
	ConfigFileReference::Target script = ConfigFileReference::target(configPath, cmd.scriptPath);
	if (!script)
		return LineOutcome::malformed(script.problem(L"liveprog script"));

	std::string utf8Bytes;
	{
		platform::FileHandle file = script.path.leaf();
		if (file != platform::invalidFileHandle)
		{
			const std::int64_t size = platform::fileSize(file);
			if (size > 0)
			{
				utf8Bytes.resize(static_cast<size_t>(size));
				size_t total = 0;
				while (total < utf8Bytes.size())
				{
					const size_t read = platform::readFile(file, utf8Bytes.data() + total, utf8Bytes.size() - total);
					if (read == 0)
						break;
					total += read;
				}
				utf8Bytes.resize(total);
			}
		}
	}

	LiveprogScriptInfo info;
	if (!LiveprogScript::parse(script.path.path(), utf8Bytes, info))
		return LineOutcome::malformed(
			L"the liveprog script \"" + script.path.path() + L"\" has no @sample section");

	auto reportLoadFailure = [engine = engine(), command](const std::wstring& reason) {
		if (engine != nullptr)
			engine->reportParseError(command, reason);
	};

	return LineOutcome::produced(singleFilter(makeFilter<LiveprogFilter>(
		script.path.path(), std::move(script.path), command, std::move(cmd.parameterValues),
		std::move(reportLoadFailure))));
}
