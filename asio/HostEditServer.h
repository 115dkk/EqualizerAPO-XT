/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The independent parameter-edit pipe served by EqualizerAPOHost. Each pipe
	connection owns one plug-in instance and runs on its own worker thread.
*/

#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "asio/HostControlServer.h"

namespace eapo::asio
{
	struct PanelEnvironment;
	class HostUiThread;

	struct HostEditOptions
	{
		std::wstring endpoint;
		uint32_t frameTimeoutMs = 10000;
		uint32_t idleTimeoutMs = 10 * 60 * 1000;
		// Not owned. Null for a host that shows no plug-in editors.
		PanelEnvironment* panels = nullptr;
		HostUiThread* uiThread = nullptr;
	};

	class HostEditServer
	{
	public:
		HostEditServer(HostEditOptions options, HostActivity& activity);
		~HostEditServer();

		HostEditServer(const HostEditServer&) = delete;
		HostEditServer& operator=(const HostEditServer&) = delete;

		int run() noexcept;
		void requestStop() noexcept;
		uint32_t activeSessions() const noexcept { return activeSessions_.load(std::memory_order_acquire); }

	private:
		struct SessionControl;
		struct Worker;

		void serveSession(const std::shared_ptr<SessionControl>& control) noexcept;
		void reapFinishedWorkers();
		void stopAndJoinWorkers() noexcept;

		HostEditOptions options_;
		HostActivity& activity_;
		std::atomic<bool> stopping_{false};
		std::atomic<uint32_t> activeSessions_{0};
		std::mutex workersMutex_;
		std::vector<std::unique_ptr<Worker>> workers_;
	};
}
