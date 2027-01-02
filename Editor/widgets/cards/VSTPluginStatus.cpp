/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "VSTPluginStatus.h"

#include <QCoreApplication>

VSTPluginStatus VSTPluginStatus::loaded(AbstractLibrary::InitializeResult result, const std::optional<QString>& name,
	bool card)
{
	VSTPluginStatus status;
	switch (result)
	{
	case AbstractLibrary::InitializeResult::Loaded:
	case AbstractLibrary::InitializeResult::AlreadyLoaded:
		if (name)
		{
			status.text = *name;
			return status;
		}
		status.text = QCoreApplication::translate("VSTPluginFilterGUI", "Plugin crashed during initialization.");
		break;
	case AbstractLibrary::InitializeResult::FileNotFound:
		status.libraryMissing = true;
		if (!card)
			status.text = QCoreApplication::translate("VSTPluginFilterGUI", "File not found.");
		break;
	case AbstractLibrary::InitializeResult::LoadingFailed:
	case AbstractLibrary::InitializeResult::PluginFault:
		status.text = QCoreApplication::translate("VSTPluginFilterGUI", "Library could not be loaded.");
		break;
	case AbstractLibrary::InitializeResult::FunctionsMissing:
		status.text = QCoreApplication::translate("VSTPluginFilterGUI", "Library does not contain needed functions.");
		break;
	case AbstractLibrary::InitializeResult::WrongArchitecture:
	{
#ifdef _WIN64
		int bitDepth = 64;
#else
		int bitDepth = 32;
#endif
		status.text = QCoreApplication::translate("VSTPluginFilterGUI",
			"Library has the wrong architecture. Only %1-bit libraries are supported.").arg(bitDepth);
		break;
	}
	}
	status.critical = true;
	return status;
}
