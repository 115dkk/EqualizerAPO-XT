/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2014-2017  Jonas Thedering
    Copyright (C) 2026 115dkk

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

#include "VolumeWatcher.h"

#ifdef Q_OS_WIN
#include "Editor/FilterTable.h"

VolumeWatcher::VolumeWatcher(FilterTable& table)
	: table(table)
{
	QObject::connect(&timer, &QTimer::timeout, &timer, [this] { checkVolume(); });
	timer.start(10);
}

void VolumeWatcher::checkVolume()
{
	if (volumeController == nullptr)
	{
		volumeController = std::make_unique<VolumeController>();
		volumeController->getVolume(lastVolume);
	}
	else
	{
		double volume;
		HRESULT res = volumeController->getVolume(volume);

		if (SUCCEEDED(res) && volume != lastVolume)
		{
			table.updateAnalysis();
			lastVolume = volume;
		}
	}
}
#endif
