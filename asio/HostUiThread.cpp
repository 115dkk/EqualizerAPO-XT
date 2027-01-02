/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/HostUiThread.h"

#include <chrono>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <ole2.h>

#include "platform/windows/Win32Resource.h"
#include "services/logging/Logging.h"
#include "vst/PluginCallGuard.h"

namespace eapo::asio
{
namespace
{
	constexpr UINT workMessage = WM_APP + 1;
	constexpr UINT stopMessage = WM_APP + 2;
	constexpr wchar_t windowClassName[] = L"EqualizerAPOHostUiThread";

	thread_local HostUiThread* currentThread = nullptr;
}

HostUiThread::~HostUiThread()
{
	stop();
}

HostUiThread* HostUiThread::current() noexcept
{
	return currentThread;
}

bool HostUiThread::start()
{
	if (thread_.joinable())
		return false;
	const auto started = std::make_shared<Completion>();
	try
	{
		thread_ = std::thread([this, started] { runLoop(started); });
	}
	catch (const std::system_error&)
	{
		return false;
	}
	std::unique_lock<std::mutex> lock(started->mutex);
	started->condition.wait(lock, [&] { return started->done; });
	lock.unlock();
	if (window_ != nullptr)
		return true;
	thread_.join();
	return false;
}

void HostUiThread::stop() noexcept
{
	if (!thread_.joinable())
		return;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		accepting_ = false;
	}
	// Behind every accepted task. Only a full message queue refuses it, and
	// the loop is emptying that queue.
	while (!PostMessageW(window_, stopMessage, 0, 0) && IsWindow(window_))
		Sleep(10);
	thread_.join();
}

bool HostUiThread::isUiThread() const
{
	return currentThread == this;
}

bool HostUiThread::enqueue(Task task)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (!accepting_)
		return false;
	queued_.push_back(std::move(task));
	// One message per task: a plug-in's nested message loop then runs the next
	// task while the one that entered the loop is still on the stack.
	if (!PostMessageW(window_, workMessage, 0, 0))
	{
		queued_.pop_back();
		return false;
	}
	return true;
}

bool HostUiThread::call(const std::function<void()>& work)
{
	return call(work, 0, {}) == CallResult::Completed;
}

HostUiThread::CallResult HostUiThread::call(const std::function<void()>& work, ULONGLONG deadline,
	std::function<void(bool)> abandon)
{
	if (isUiThread())
	{
		work();
		return CallResult::Completed;
	}
	const auto completion = std::make_shared<Completion>();
	completion->deadline = deadline;
	completion->abandon = std::move(abandon);
	if (!enqueue({work, completion}))
		return CallResult::NotStarted;
	std::unique_lock<std::mutex> lock(completion->mutex);
	const auto done = [&] { return completion->done; };
	if (deadline != 0)
	{
		const ULONGLONG now = GetTickCount64();
		const auto remaining = std::chrono::milliseconds(deadline > now ? deadline - now : 0);
		if (!completion->condition.wait_for(lock, remaining, done))
		{
			completion->expired = true;
			return completion->started ? CallResult::ExpiredWhileRunning : CallResult::NotStarted;
		}
	}
	else
		completion->condition.wait(lock, done);
	if (completion->error)
		std::rethrow_exception(completion->error);
	return CallResult::Completed;
}

bool HostUiThread::post(std::function<void()> work)
{
	return enqueue({std::move(work), nullptr});
}

void HostUiThread::setFaultHandler(std::function<void(unsigned long)> handler)
{
	faultHandler_ = std::move(handler);
}

bool HostUiThread::insideNestedLoop() const noexcept
{
	return workDepth_ > 1 || (workDepth_ == 1 && !dispatchingWork_);
}

bool HostUiThread::runNext()
{
	Task task;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (queued_.empty())
			return false;
		task = std::move(queued_.front());
		queued_.pop_front();
	}
	std::exception_ptr error;
	bool expired = false;
	if (task.completion)
	{
		std::lock_guard<std::mutex> lock(task.completion->mutex);
		if (task.completion->deadline != 0 && GetTickCount64() >= task.completion->deadline)
			task.completion->expired = true;
		expired = task.completion->expired;
		task.completion->started = !expired;
	}
	++workDepth_;
	// Guarded apart from the dispatch around it: a fault that unwound past
	// this function would leave the caller waiting for its completion.
	const PluginCallResult result = pluginCallGuarded([&] {
		try { if (!expired) task.work(); }
		catch (...) { error = std::current_exception(); }
	});
	if (!result)
	{
		LogFStatic(L"Engine host: work on the plug-in UI thread raised 0x%08lX", result.exceptionCode);
		error = std::make_exception_ptr(std::runtime_error("A plug-in call raised a structured exception."));
	}
	if (task.completion)
	{
		std::unique_lock lock(task.completion->mutex);
		if (task.completion->expired)
		{
			lock.unlock();
			if (task.completion->abandon)
				task.completion->abandon(task.completion->started);
		}
		else
		{
			task.completion->error = error;
			task.completion->done = true;
			task.completion->condition.notify_one();
		}
	}
	else if (error && result)
		LogFStatic(L"Engine host: posted work on the plug-in UI thread threw an exception");
	--workDepth_;
	return true;
}

LRESULT CALLBACK HostUiThread::windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (currentThread != nullptr && message == workMessage)
	{
		currentThread->runNext();
		return 0;
	}
	if (currentThread != nullptr && message == stopMessage)
	{
		currentThread->stopRequested_ = true;
		// Also ends a nested message loop, which posts the quit again for the
		// loop below it.
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(window, message, wParam, lParam);
}

void HostUiThread::runLoop(const std::shared_ptr<Completion>& started)
{
	// Editors register drop targets and open clipboards.
	const HRESULT ole = OleInitialize(nullptr);
	WNDCLASSW windowClass = {};
	windowClass.lpfnWndProc = &HostUiThread::windowProc;
	windowClass.hInstance = GetModuleHandleW(nullptr);
	windowClass.lpszClassName = windowClassName;
	RegisterClassW(&windowClass);
	winutil::UniqueWindowHandle window(CreateWindowExW(0, windowClassName, L"", 0, 0, 0, 0, 0,
		HWND_MESSAGE, nullptr, windowClass.hInstance, nullptr));
	const bool usable = static_cast<bool>(window);
	{
		std::lock_guard<std::mutex> lock(mutex_);
		window_ = window.get();
		accepting_ = usable;
	}
	currentThread = this;
	{
		std::lock_guard<std::mutex> lock(started->mutex);
		started->done = true;
		started->condition.notify_one();
	}

	while (usable)
	{
		bool quit = false;
		// GetMessage is inside the guard as well: it delivers messages that
		// other threads send, and those enter a plug-in's window procedure too.
		const PluginCallResult result = pluginCallGuarded([&] {
			dispatchingWork_ = false;
			MSG message;
			if (GetMessageW(&message, nullptr, 0, 0) <= 0)
			{
				quit = true;
				return;
			}
			dispatchingWork_ = message.hwnd == window_;
			TranslateMessage(&message);
			DispatchMessageW(&message);
		});
		if (!result)
		{
			LogFStatic(L"Engine host: a plug-in window raised 0x%08lX", result.exceptionCode);
			// A copy: the handler unregisters itself.
			const auto handler = faultHandler_;
			if (handler)
				handler(result.exceptionCode);
		}
		// A plug-in can post a quit message of its own.
		if (quit && stopRequested_)
			break;
	}

	dispatchingWork_ = true;
	while (runNext())
	{
	}
	faultHandler_ = nullptr;
	currentThread = nullptr;
	window.reset();
	if (SUCCEEDED(ole))
		OleUninitialize();
}
}
