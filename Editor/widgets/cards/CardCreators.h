/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

class FilterTable;
class IFilterGUI;
class QString;

namespace CardEditors
{
IFilterGUI* createChannel(FilterTable*, const QString&, const QString&);
IFilterGUI* createConvolution(FilterTable*, const QString&, const QString&);
IFilterGUI* createDelay(FilterTable*, const QString&, const QString&);
IFilterGUI* createDevice(FilterTable*, const QString&, const QString&);
IFilterGUI* createDither(FilterTable*, const QString&, const QString&);
IFilterGUI* createEffect(FilterTable*, const QString&, const QString&);
IFilterGUI* createFilter(FilterTable*, const QString&, const QString&);
IFilterGUI* createGraphicEQ(FilterTable*, const QString&, const QString&);
IFilterGUI* createHilbert(FilterTable*, const QString&, const QString&);
IFilterGUI* createInclude(FilterTable*, const QString&, const QString&);
IFilterGUI* createMultiConvolution(FilterTable*, const QString&, const QString&);
IFilterGUI* createNewChannel(FilterTable*, const QString&, const QString&);
IFilterGUI* createPreamp(FilterTable*, const QString&, const QString&);
IFilterGUI* createSend(FilterTable*, const QString&, const QString&);
IFilterGUI* createSpatialObjects(FilterTable*, const QString&, const QString&);
IFilterGUI* createStage(FilterTable*, const QString&, const QString&);
IFilterGUI* createSubwooferRouting(FilterTable*, const QString&, const QString&);
IFilterGUI* createVSTPlugin(FilterTable*, const QString&, const QString&);
IFilterGUI* createVelvet(FilterTable*, const QString&, const QString&);
}
