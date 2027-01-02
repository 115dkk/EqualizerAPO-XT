/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <span>

class FilterTable;
class IFilterGUI;
class QString;

namespace CardEditors
{
using Creator = IFilterGUI* (*)(FilterTable*, const QString&, const QString&);
struct Entry
{
	const char* command = nullptr;
	Creator create = nullptr;
	bool dynamic = false;
	bool (*accepts)(const QString&, const QString&) = nullptr;
};

std::span<const Entry> entries();
Creator find(const QString& command, const QString& parameters);
bool acceptsFilterLine(const QString& command, const QString& parameters);
}
