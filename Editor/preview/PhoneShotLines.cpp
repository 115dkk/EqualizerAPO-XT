/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "PhoneShotLines.h"

#include "Editor/widgets/FilterCommandCatalog.h"

namespace
{
QString commandLine(const char* keyword)
{
	return FilterCommandCatalog::sceneLine(QLatin1String(keyword));
}
}

QStringList PhoneShots::representativeLines()
{
	return {
		QString(),
		QStringLiteral("plain note line without a command"),
		commandLine("#"),
		commandLine("Preamp"),
		QStringLiteral("# Preamp: -3 dB"),
		commandLine("Filter"),
		QStringLiteral("Filter: ON IIR Order 2 Coefficients 0.2929 0.5858 0.2929 1.0 -0.0 0.1716"),
		QStringLiteral("Filter 4: ON AP Fc 900 Hz BW Oct 1"),
		commandLine("Delay"),
		commandLine("Hilbert"),
		commandLine("Velvet"),
		commandLine("Contour"),
		commandLine("BassShape"),
		commandLine("TrebleLift"),
		commandLine("Harmonics"),
		commandLine("StereoWidth"),
		commandLine("Compressor"),
		commandLine("Limiter"),
		commandLine("GraphicEQ"),
		commandLine("Copy"),
		commandLine("Channel"),
		commandLine("NewChannel"),
		commandLine("Send"),
		QStringLiteral("Include: missing.txt"),
		QStringLiteral("Convolution: missing.wav"),
		QStringLiteral("MultiConvolution: L=0+1 R=2+3 missing.wav"),
		QStringLiteral("VSTPlugin: Library missing.vst3 Input Stereo Output Stereo"),
		commandLine("Device"),
		commandLine("Stage"),
		commandLine("LoudnessCorrection"),
		QStringLiteral("SubwooferRouting: Profile \"missing.swxt.json\""),
		commandLine("If"),
		commandLine("ElseIf"),
		commandLine("Else"),
		commandLine("EndIf"),
		commandLine("Eval"),
		// At the end, so the cards above keep their numbers.
		commandLine("Dither"),
		commandLine("SpatialObjects")
	};
}
