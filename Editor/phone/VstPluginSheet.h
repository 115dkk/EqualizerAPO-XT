/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <functional>

#include <QString>

class QWidget;
class VstPluginLibrary;

// The phone's Locate for a VST card: the plug-ins in the application's own
// folder (Editor/widgets/cards/VstPluginLibrary.h), each with its format, a
// check on the current one and a remove button, and an Import row that
// copies a plug-in in from the phone's storage. Choosing an entry, or an
// import that succeeds, calls chosen with the entry's path and closes the
// sheet.
void openVstPluginSheet(QWidget* parent, VstPluginLibrary* library, const QString& currentPath,
	std::function<void(const QString&)> chosen);
