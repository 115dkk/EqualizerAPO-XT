/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <memory>
#include <string>

#include "platform/PlatformTypes.h"

namespace eapo::ipc::send
{
class SendRingPosix
{
public:
	SendRingPosix(const std::wstring& mappingObjectName, const std::wstring& eventObjectName);
	void* region() const noexcept { return region_.get(); }
	HANDLE readyEvent() const noexcept { return nullptr; }
	void touchAllPages() noexcept;
	bool signal() const noexcept { return true; }
private:
	std::shared_ptr<void> region_;
};
}
