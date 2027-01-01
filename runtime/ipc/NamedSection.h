/*
	This file is part of EqualizerAPO-XT.
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "platform/windows/Win32Resource.h"

namespace eapo::ipc
{
winutil::UniqueLocalPtr<void> securityDescriptor(const wchar_t* sddl) noexcept;

enum class Writers { Exclusive, Shared };
DWORD createSection(const wchar_t* name, const wchar_t* sddl, DWORD bytes, Writers writers,
	winutil::UniqueHandle& mapping, winutil::UniqueMappedView& view) noexcept;
}
