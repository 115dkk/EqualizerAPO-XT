/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "IRegistry.h"
#include "RegistryError.h"
#include "RegistryPaths.h"
#include "RegistrySettings.h"

bool readParallelConvolution(const IRegistry& registry) noexcept
{
	try
	{
		return registry.readValue(APP_REGPATH, parallelConvolutionValueName) != L"false";
	}
	catch (const RegistryError&)
	{
		return true;
	}
}

bool readIgnoreConvolutionSilence(const IRegistry& registry) noexcept
{
	try
	{
		return registry.readValue(APP_REGPATH, ignoreConvolutionSilenceValueName) != L"false";
	}
	catch (const RegistryError&)
	{
		return true;
	}
}

bool readManageProcessorMinimum(const IRegistry& registry) noexcept
{
	try
	{
		// On unless the value says false, like the two convolution options: the
		// measured cost is a few watts while a heavy chain plays and nothing
		// otherwise (maintainer's decision, 2026-12-11).
		return registry.readValue(APP_REGPATH, manageProcessorMinimumValueName) != L"false";
	}
	catch (...)
	{
		return true;
	}
}

bool readSpatialObjectTap(const IRegistry& registry) noexcept
{
	try
	{
		return registry.readValue(APP_REGPATH, spatialObjectTapValueName) == L"true";
	}
	catch (...)
	{
		return false;
	}
}

bool readSpatialObjectSilence(const IRegistry& registry) noexcept
{
	try
	{
		return registry.readValue(APP_REGPATH, spatialObjectSilenceValueName) == L"true";
	}
	catch (...)
	{
		return false;
	}
}

bool readEfficiencyCoreProcessing(const IRegistry& registry) noexcept
{
	try
	{
		return registry.readValue(APP_REGPATH, efficiencyCoreProcessingValueName) == L"true";
	}
	catch (...)
	{
		return false;
	}
}
