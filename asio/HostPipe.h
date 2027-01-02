/*
	This file is part of EqualizerAPO-XT.
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

#include "platform/windows/Win32Resource.h"

namespace eapo::asio
{
	enum class HostPipe { Control, Edit };

	// The handler can move the checked pipe to a worker. Otherwise the listener
	// disconnects it on return. False ends the listener with an error.
	int serveHostPipe(HostPipe kind, const std::wstring& name, std::atomic<bool>& stopping,
		const std::function<bool(winutil::UniqueHandle&)>& serve,
		const std::function<bool()>& idleExpired = {}, std::atomic<uint64_t>* handoffs = nullptr);
}
