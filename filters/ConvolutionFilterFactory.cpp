/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2015  Jonas Thedering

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

#include "runtime/memory/AlignedMemory.h"
#include "services/logging/Logging.h"
#include "services/registry/RegistryPaths.h"
#include "services/registry/RegistrySettings.h"
#include "engine/FilterEngine.h"
#include "ConvolutionCommand.h"
#include "services/security/ConfigFileReference.h"
#include "ConvolutionFilter.h"
#include "ImpulseResponseConvolver.h"
#include "filters/FilterFactoryRegistry.h"
#include "ConvolutionFilterFactory.h"

REGISTER_FILTER_FACTORY(FilterFactoryPriority::Convolution, ConvolutionFilterFactory, L"Convolution")

using std::vector;
using std::wstring;

LineOutcome ConvolutionFilterFactory::createFilter(const wstring& configPath, wstring& command, wstring& parameters)
{
	ConvolutionCommand cmd;
	// parse() answers false only for another command's line, so everything below
	// is this factory's own line and its failures are this factory's to report.
	if (!ConvolutionCommand::parse(command, parameters, cmd))
		return LineOutcome::notMine();

	ImpulseResponseFilterSetup setup;
	wstring problem;
	if (!prepareImpulseResponseFilter(engine(), configPath, cmd.path, command, setup, problem))
		return LineOutcome::malformed(problem);

	return LineOutcome::produced(singleFilter(makeFilter<ConvolutionFilter>(
		std::move(setup.file), setup.ignoreTrailingSilence, setup.parallelConvolution,
		std::move(setup.reportLoadFailure))));
}
