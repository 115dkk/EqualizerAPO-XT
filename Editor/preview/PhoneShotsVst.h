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
#include "Editor/widgets/cards/VstPluginLibrary.h"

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
// plug-in), none, three whose next import fails, or three of the three kinds
// (Android, Linux, and the staged plug-in as the Windows one).
enum class Library { Three, Empty, FailingImport, Kinds };
void setLibrary(Library state);
VstPluginLibrary* library();

// What the staged library reports doing (VstPluginLibrary::progress), and
// progressChanged with it. cancelImport() and unpackRuntime() return it to
// Idle.
void setProgress(VstPluginLibrary::Activity activity, qint64 done = 0, qint64 total = 0);
// The import under way fails with the backend's sentence: Idle, then failed().
void failImport(const QString& message);

// Whether the staged plug-in's backend answers as the phone's does for a
// Windows plug-in: not loaded, its parameters out of reach, a quiet status.
// The cards built already draw again.
void setWindowsPlugin(bool windows);

// The factory's preview branch: a backend for the staged plug-in, or nullptr.
std::unique_ptr<VstCardBackend> makeBackend(const std::wstring& path, const std::wstring& chunk,
	const VstCardBackend::Parameters& parameters);
}
