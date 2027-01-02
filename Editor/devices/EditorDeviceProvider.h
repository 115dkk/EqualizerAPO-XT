/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once
#include <QtGlobal>
#include <memory>
#include <vector>
#include "devices/AbstractAPOInfo.h"
#ifdef Q_OS_WIN
#include "devices/DeviceAPOInfo.h"
#endif

namespace EditorDeviceProvider
{
#ifdef Q_OS_WIN
inline std::vector<std::shared_ptr<AbstractAPOInfo>> loadAllInfos(bool input)
{
	return DeviceAPOInfo::loadAllInfos(input);
}
#else
std::vector<std::shared_ptr<AbstractAPOInfo>> loadAllInfos(bool input);
#endif
}
