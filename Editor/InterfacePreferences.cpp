/*
	This file is part of EqualizerAPO, a system-wide equalizer.
	Copyright (C) 2016  Jonas Thedering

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

#include "InterfacePreferences.h"
#include "services/settings/EditorSettings.h"

namespace EditorSettings
{
double knobGainRange()
{
	QSettings settings = openStore();
	const double range = settings.value(QLatin1String(Keys::KnobGainRange), 20.0).toDouble();
	return qBound(1.0, range, 100.0);
}

void setKnobGainRange(double range)
{
	QSettings settings = openStore();
	settings.setValue(QLatin1String(Keys::KnobGainRange), qBound(1.0, range, 100.0));
}

bool useNativeFileDialog()
{
	QSettings settings = openStore();
	return settings.value(QLatin1String(Keys::NativeFileDialog), false).toBool();
}

void setUseNativeFileDialog(bool native)
{
	QSettings settings = openStore();
	settings.setValue(QLatin1String(Keys::NativeFileDialog), native);
}
}
