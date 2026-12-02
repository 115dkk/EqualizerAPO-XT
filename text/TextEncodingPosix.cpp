/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "platform/windows/TextEncoding.h"
#include "text/WideString.h"

std::wstring wintext::toWideString(const std::string& value, unsigned)
{
	return text::fromUtf8(value);
}

std::string wintext::toNarrowString(const std::wstring& value, unsigned)
{
	return text::toUtf8(value);
}
