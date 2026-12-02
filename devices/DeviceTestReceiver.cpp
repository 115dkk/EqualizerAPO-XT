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

#include "stdafx.h"
#include <algorithm>
#include "platform/windows/Win32Error.h"
#include "services/app/ProcessShutdown.h"
#include "services/logging/Logging.h"
#include "platform/windows/Win32Resource.h"
#include "platform/windows/NamedPipeSecurity.h"
#include <memory>
#include <vector>
#include "devices/DeviceTestReceiver.h"

ReceiveThread::ReceiveThread(const std::wstring& pipeName, const std::wstring& securitySddl)
	: pipeName(pipeName), securitySddl(securitySddl)
{
	stopEvent.reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));
	if (!stopEvent)
		throw ReceiveException(L"Could not create named pipe: " + win32::errorMessage(GetLastError()));
	thread = std::thread(&ReceiveThread::run, this);
	std::unique_lock lock(mutex);
	cond.wait(lock, [this] { return ready; });
}

ReceiveThread::~ReceiveThread()
{
	stop();
}

void ReceiveThread::stop()
{
	if (!thread.joinable())
		return;

	// A pipe client can stop sending indefinitely. Five seconds bounds its
	// cancellation and the receive thread's native teardown (audit #467 TD-58).
	constexpr DWORD kReceiveShutdownTimeoutMs = 5000;
	ProcessShutdown::run({{ [this] { return L"DeviceSelector receive thread (" + pipeName + L")"; }, [this] {
		const ULONGLONG deadline = GetTickCount64() + kReceiveShutdownTimeoutMs;
		stopping.store(true, std::memory_order_relaxed);
		SetEvent(stopEvent.get());
		for (;;)
		{
			// Replace the old stop-message WriteFile/FlushFileBuffers: either
			// could block on a peer. Cancellation itself does not wait. Retry
			// because the receiver can enter ReadFile just after a cancellation
			// finds no pending I/O. A peer ignoring cancellation is handled by
			// testShutdownSequenceTimeoutSkipsApplyAndLaterWaits, audit #467 TD-58.
			CancelSynchronousIo(thread.native_handle());
			const ULONGLONG now = GetTickCount64();
			if (now >= deadline)
				return false;
			constexpr DWORD kCancelRetryMs = 50; // Cover the check/enter-I/O race without spinning.
			const DWORD remaining = static_cast<DWORD>(deadline - now);
			const DWORD result = WaitForSingleObject(thread.native_handle(), (std::min)(remaining, kCancelRetryMs));
			if (result == WAIT_OBJECT_0)
			{
				thread.join();
				return true;
			}
			if (result != WAIT_TIMEOUT)
				return false;
		}
	} }});
}

namespace
{
struct PipeOperation
{
	winutil::UniqueHandle pipe;
	winutil::UniqueHandle event;
	OVERLAPPED io = {};
	char buffer[1024] = {};
	bool reading = false;
	bool pending = false;
	DWORD error = ERROR_SUCCESS;
	DWORD bytes = 0;

	~PipeOperation()
	{
		// audit #566 TD-89: an OVERLAPPED and its buffer outlive cancellation.
		if (pending)
		{
			CancelIoEx(pipe.get(), &io);
			DWORD ignored = 0;
			GetOverlappedResult(pipe.get(), &io, &ignored, TRUE);
		}
	}

	void begin(bool read)
	{
		reading = read;
		io = {};
		io.hEvent = event.get();
		ResetEvent(event.get());
		bytes = 0;
		const BOOL ok = read ? ReadFile(pipe.get(), buffer, sizeof(buffer), &bytes, &io) : ConnectNamedPipe(pipe.get(), &io);
		error = ok ? ERROR_SUCCESS : GetLastError();
		if (!read && error == ERROR_PIPE_CONNECTED)
			error = ERROR_SUCCESS;
		pending = error == ERROR_IO_PENDING;
		if (!pending)
			SetEvent(event.get());
	}

	void complete()
	{
		if (pending)
		{
			const BOOL ok = GetOverlappedResult(pipe.get(), &io, &bytes, FALSE);
			error = ok ? ERROR_SUCCESS : GetLastError();
			pending = error == ERROR_IO_INCOMPLETE;
		}
	}
};
}

void ReceiveThread::run()
{
	try
	{
		// Who may touch the pipe is spelled out in NamedPipeSecurity.h; it used
		// to be a NULL DACL, which let any account add an instance of its own
		// and receive audiodg's messages (audit #348 TD-46).
		winutil::pipes::PipeSecurity security(securitySddl);
		if (!security.valid())
			throw ReceiveException(L"Could not build the pipe's security descriptor: " + win32::errorMessage(security.error()));
		const std::wstring fullPipeName = L"\\\\.\\pipe\\" + pipeName;
		std::list<std::unique_ptr<PipeOperation>> operations;
		const auto createInstance = [&](bool first) {
			auto operation = std::make_unique<PipeOperation>();
			operation->pipe.reset(CreateNamedPipeW(fullPipeName.c_str(),
				PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
				PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
				PIPE_UNLIMITED_INSTANCES, 0, sizeof(operation->buffer), 0, security.attributes()));
			if (!operation->pipe)
			{
				const DWORD error = GetLastError();
				if (first && error == ERROR_ACCESS_DENIED)
					throw ReceiveException(L"Another program already holds the pipe " + fullPipeName);
				throw ReceiveException(L"Could not create named pipe: " + win32::errorMessage(error));
			}
			operation->event.reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));
			if (!operation->event)
				throw ReceiveException(L"Could not create named pipe: " + win32::errorMessage(GetLastError()));
			operation->begin(false);
			operations.push_back(std::move(operation));
		};
		// The first instance has to be the first one of that name, so a
		// program that took the name earlier is found here instead of
		// receiving the test's messages.
		createInstance(true);
		createInstance(false);
		{
			std::scoped_lock lock(mutex);
			ready = true;
			cond.notify_all();
		}
		while (!stopping.load(std::memory_order_relaxed))
		{
			std::vector<HANDLE> events{stopEvent.get()};
			for (const auto& operation : operations)
				if (events.size() < MAXIMUM_WAIT_OBJECTS)
					events.push_back(operation->event.get());
			// Large bursts are scanned in full after a bounded wait, rather
			// than passing more than MAXIMUM_WAIT_OBJECTS to Win32.
			const DWORD wait = WaitForMultipleObjects(static_cast<DWORD>(events.size()), events.data(), FALSE,
				operations.size() >= MAXIMUM_WAIT_OBJECTS ? 10 : INFINITE);
			if (wait == WAIT_FAILED)
				throw ReceiveException(L"Could not read from pipe: " + win32::errorMessage(GetLastError()));
			for (auto it = operations.begin(); it != operations.end() && !stopping.load(std::memory_order_relaxed);)
			{
				PipeOperation& operation = **it;
				if (WaitForSingleObject(operation.event.get(), 0) != WAIT_OBJECT_0)
				{
					++it;
					continue;
				}
				operation.complete();
				if (operation.pending)
				{
					++it;
					continue;
				}
				if (!operation.reading)
				{
					// The next instance exists before this one closes, so the name is
					// never free for another program to take between two clients.
					// audit #566 TD-89: replenish the two listeners before reading
					// a connected client; stalled clients do not consume listeners.
					createInstance(false);
					if (operation.error == ERROR_SUCCESS)
					{
						operation.begin(true);
						continue;
					}
				}
				if (operation.reading && operation.error == ERROR_SUCCESS && operation.bytes != 0)
				{
					std::scoped_lock lock(mutex);
					answers.emplace_back(operation.buffer, operation.bytes);
					cond.notify_all();
				}
				else
					clientFailures.fetch_add(1, std::memory_order_relaxed);
				DisconnectNamedPipe(operation.pipe.get());
				it = operations.erase(it);
			}
		}
	}
	catch (const ReceiveException& e)
	{
		std::scoped_lock lock(mutex);
		caughtException = e;
		ready = true;
		cond.notify_all();
	}
}
