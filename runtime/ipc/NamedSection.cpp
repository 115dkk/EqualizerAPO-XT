/*
	This file is part of EqualizerAPO-XT.
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "NamedSection.h"
#include <sddl.h>

namespace eapo::ipc
{
winutil::UniqueLocalPtr<void> securityDescriptor(const wchar_t* sddl) noexcept
{
	winutil::UniqueLocalPtr<void> descriptor;
	if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, descriptor.put(), nullptr))
		return {};
	return descriptor;
}

DWORD createSection(const wchar_t* name, const wchar_t* sddl, DWORD bytes, Writers writers,
	winutil::UniqueHandle& mapping, winutil::UniqueMappedView& view) noexcept
{
	if (name == nullptr || *name == L'\0')
		return ERROR_INVALID_NAME;
	const auto descriptor = securityDescriptor(sddl);
	if (!descriptor)
		return GetLastError();
	SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), descriptor.get(), FALSE};
	mapping.reset(CreateFileMappingW(INVALID_HANDLE_VALUE, &security, PAGE_READWRITE, 0, bytes, name));
	const DWORD error = GetLastError();
	if (!mapping || (writers == Writers::Exclusive && error == ERROR_ALREADY_EXISTS))
		return error;
	view.reset(MapViewOfFile(mapping.get(), FILE_MAP_WRITE, 0, 0, bytes));
	return view ? ERROR_SUCCESS : GetLastError();
}
}
