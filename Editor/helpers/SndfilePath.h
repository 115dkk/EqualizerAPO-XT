/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once
#include <QString>
#ifdef Q_OS_WIN
#define ENABLE_SNDFILE_WINDOWS_PROTOTYPES 1
#endif
#include <sndfile.h>

inline SNDFILE* openSndfile(const QString& path, int mode, SF_INFO* info)
{
#ifdef Q_OS_WIN
	return sf_wchar_open(path.toStdWString().c_str(), mode, info);
#else
	return sf_open(path.toUtf8().constData(), mode, info);
#endif
}
