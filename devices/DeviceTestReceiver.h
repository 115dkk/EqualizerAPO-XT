/*
	This file is part of EqualizerAPO, a system-wide equalizer.
	Copyright (C) 2024  Jonas Thedering

	This program is free software; you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation; either version 2 of the License, or
	(at your option) any later version.

	This program is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License along
	with this program; if not, write to the Free Software Foundation, Inc.,
	51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#pragma once

#include <atomic>
#include <exception>
#include <string>
#include <thread>
#include <mutex>
#include <list>
#include <winsock2.h>
#include <condition_variable>
#include "platform/windows/NamedPipeSecurity.h"

#include "runtime/errors/WideError.h"

class ReceiveException : public WideError
{
public:
	ReceiveException()
		: WideError(std::wstring())
	{
	}

	ReceiveException(const std::wstring& message)
		: WideError(message)
	{
	}

	bool isEmpty() const
	{
		return getMessage().empty();
	}
};

class ReceiveThread
{
public:
	ReceiveThread(const std::wstring& pipeName, const std::wstring& securitySddl = winutil::pipes::kDeviceTestServerSddl,
		void (*beforeListen)() = nullptr);
	~ReceiveThread();
	template<class Clock, class Duration> std::string waitUntil(const std::chrono::time_point<Clock, Duration>& time)
	{
		std::unique_lock lock(mutex);
		while (answers.empty() && !caughtException)
		{
			if (cond.wait_until(lock, time) == std::cv_status::timeout)
				break;
		}

		if (caughtException)
		{
			try { std::rethrow_exception(caughtException); }
			catch (const ReceiveException&) { throw; }
			catch (const std::exception&) { throw ReceiveException(L"Could not read from pipe"); }
		}

		std::string answer;
		if (!answers.empty())
		{
			answer = answers.front();
			answers.pop_front();
		}

		return answer;
	}

	void stop();
	unsigned failedClients() const { return clientFailures.load(std::memory_order_relaxed); }

private:
	void run(void (*beforeListen)());

	const std::wstring pipeName;
	const std::wstring securitySddl;
	winutil::UniqueHandle stopEvent;
	std::thread thread;
	bool ready = false;
	std::atomic<unsigned> clientFailures{0};
	std::atomic<bool> stopping{false};
	std::list<std::string> answers;
	std::mutex mutex;
	std::condition_variable cond;
	std::exception_ptr caughtException;
};
