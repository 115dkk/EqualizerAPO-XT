/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The engine host's thread for plug-in windows. Plug-ins built on JUCE bind
	to the thread of their module's first instance, and this process holds audio
	and edit instances of the same module. Both have to be initialized on the
	thread that shows the editor, so the host installs this runner before any
	stream or edit session can open a plug-in.
*/

#pragma once

#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

#include "vst/PluginUiThread.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace eapo::asio
{
	class HostUiThread final : public PluginUiThread::Runner
	{
	public:
		HostUiThread() = default;
		~HostUiThread() override;
		HostUiThread(const HostUiThread&) = delete;
		HostUiThread& operator=(const HostUiThread&) = delete;

		// False when the thread or its window could not be created. One start
		// per object.
		bool start();
		// Refuses new work, runs what was accepted and joins the thread. Not
		// callable from the UI thread.
		void stop() noexcept;

		bool isUiThread() const override;
		// A structured exception in the work is contained here and reaches the
		// caller as std::runtime_error.
		bool call(const std::function<void()>& work) override;
		enum class CallResult { Completed, NotStarted, ExpiredWhileRunning };
		// Only for owned work. On expiry the caller returns immediately; the UI
		// thread runs abandon instead of queued work or after work already started.
		CallResult call(const std::function<void()>& work, ULONGLONG deadline, std::function<void(bool started)> abandon);
		bool post(std::function<void()> work) override;

		// The object whose thread this is, or null on any other thread.
		static HostUiThread* current() noexcept;

		// Both for the UI thread only.
		// Receives the code of a fault raised by a dispatched window message.
		void setFaultHandler(std::function<void(unsigned long)> handler);
		// True for work that runs inside a message loop of a plug-in's own (a
		// menu, a message box). The plug-in's code is on the stack below it, so
		// that work must not destroy the instance.
		bool insideNestedLoop() const noexcept;

	private:
		struct Completion
		{
			std::mutex mutex;
			std::condition_variable condition;
			ULONGLONG deadline = 0;
			bool done = false;
			bool started = false;
			bool expired = false;
			std::function<void(bool started)> abandon;
			std::exception_ptr error;
		};
		struct Task
		{
			std::function<void()> work;
			std::shared_ptr<Completion> completion;
		};

		static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
		void runLoop(const std::shared_ptr<Completion>& started);
		bool enqueue(Task task);
		bool runNext();

		std::thread thread_;
		std::mutex mutex_;
		std::deque<Task> queued_;
		bool accepting_ = false;
		HWND window_ = nullptr;

		// Accessed on the UI thread only.
		std::function<void(unsigned long)> faultHandler_;
		bool stopRequested_ = false;
		bool dispatchingWork_ = false;
		int workDepth_ = 0;
	};
}
