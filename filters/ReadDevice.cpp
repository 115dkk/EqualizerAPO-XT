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
#include "text/WideString.h"
#include <mpParser.h>
#include "services/logging/Logging.h"
#include "engine/FilterEngine.h"
#include "filters/ConfigReaders.h"
#include "DeviceCommand.h"

using std::vector;
using std::wstring;

void config::defineDeviceConstants(FilterEngine& engine)
{
	EngineParser* parser = engine.getParser();
	parser->defineConst(L"deviceName", engine.getDeviceName());
	parser->defineConst(L"connectionName", engine.getConnectionName());
	parser->defineConst(L"deviceGuid", engine.getDeviceGuid());
}

LineOutcome config::readDevice(ConfigLine& line)
{
	DeviceCommand cmd;
	if (DeviceCommand::parse(line.command, line.parameters, cmd))
	{
		const wstring& deviceString = line.engine.getDeviceString();
		bool matches = cmd.matches(deviceString);

		Logging::log(__FILE__, __LINE__, &line.engine, true, L"%satching pattern \"%s\" with device \"%s\"",
			matches ? L"M" : L"Not m", text::trim(line.parameters).c_str(), deviceString.c_str());
		line.engine.setGate(ConfigGateKind::Device, matches);
		return LineOutcome::consumed();
	}

	return LineOutcome::notMine();
}
