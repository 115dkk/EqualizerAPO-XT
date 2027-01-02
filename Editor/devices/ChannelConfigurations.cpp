/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2015  Jonas Thedering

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

#include <QtGlobal>
#ifdef Q_OS_WIN
#include <Ks.h>
#include <KsMedia.h>
#else
#include "audio/SpeakerMasks.h"
#endif

#include "ChannelConfigurations.h"
#include <QCoreApplication>

#ifndef Q_OS_WIN
namespace {
constexpr int KSAUDIO_SPEAKER_SURROUND = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER | SPEAKER_BACK_CENTER;
constexpr int KSAUDIO_SPEAKER_5POINT1 = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER | SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT;
}
#endif

namespace ChannelConfigurations
{
const QList<ChannelConfigurationInfo>& list()
{
	static const QList<ChannelConfigurationInfo> configurations {
		{KSAUDIO_SPEAKER_MONO, QCoreApplication::translate("ChannelConfigurations", "Mono")},
		{KSAUDIO_SPEAKER_STEREO, QCoreApplication::translate("ChannelConfigurations", "Stereo")},
		{KSAUDIO_SPEAKER_QUAD, QCoreApplication::translate("ChannelConfigurations", "Quadraphonic")},
		{KSAUDIO_SPEAKER_SURROUND, QCoreApplication::translate("ChannelConfigurations", "Surround")},
		{KSAUDIO_SPEAKER_5POINT1, QCoreApplication::translate("ChannelConfigurations", "5.1")},
		{KSAUDIO_SPEAKER_5POINT1_SURROUND, QCoreApplication::translate("ChannelConfigurations", "5.1 Surround")},
		{KSAUDIO_SPEAKER_7POINT1_SURROUND, QCoreApplication::translate("ChannelConfigurations", "7.1 Surround")},
	};
	return configurations;
}
}
