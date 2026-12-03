/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

// Host preview only (EAPO_HOST_PREVIEW): stand-ins that let the phone
// gallery show a loaded VST card, its parameter sheet and the plug-in sheet,
// which the host cannot load for real. Nothing here is active unless
// PhoneShots turns it on; every other build has no such file.

#include <memory>
#include <string>

#include <QString>

#include "Editor/widgets/cards/VstCardBackend.h"

class VstPluginLibrary;

namespace PhoneShotsVst
{
// Turns staging on. A VST card whose library path is stagedPath then gets
// a backend that reports the plug-in loaded with parameters.
void setStaged(bool staged, const QString& stagedPath);
bool staged();
QString stagedPath();

// How many parameters the staged plug-in reports (six by default).
void setParameterCount(int count);

// The staged plug-in library: three entries (one of them the staged
// plug-in), none, or three whose next import fails.
enum class Library { Three, Empty, FailingImport };
void setLibrary(Library state);
VstPluginLibrary* library();

// The factory's preview branch: a backend for the staged plug-in, or nullptr.
std::unique_ptr<VstCardBackend> makeBackend(const std::wstring& path, const std::wstring& chunk,
	const VstCardBackend::Parameters& parameters);
}
