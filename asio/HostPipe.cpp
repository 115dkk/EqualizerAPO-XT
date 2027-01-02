/*
	This file is part of EqualizerAPO-XT.
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "asio/HostPipe.h"

#include <utility>

#include "asio/HostProtocol.h"
#include "platform/windows/NamedPipeSecurity.h"
#include "services/logging/Logging.h"

namespace eapo::asio
{
int serveHostPipe(HostPipe kind, const std::wstring& name, std::atomic<bool>& stopping,
	const std::function<bool(winutil::UniqueHandle&)>& serve,
	const std::function<bool()>& idleExpired, std::atomic<uint64_t>* handoffs)
{
	const bool control = kind == HostPipe::Control;
	const wchar_t* label = control ? L"ASIO control" : L"VST edit";
	winutil::pipes::PipeSecurity security(winutil::pipes::userOnlySddl(winutil::pipes::currentUserSid()));
	if (!security.valid())
	{
		LogFStatic(L"%s host: the pipe security descriptor could not be built (error %lu)", label, security.error());
		return 2;
	}
	const auto createInstance = [&](bool first) {
		winutil::UniqueHandle pipe(CreateNamedPipeW(name.c_str(),
			PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
			(control ? PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE : PIPE_TYPE_BYTE | PIPE_READMODE_BYTE) | PIPE_WAIT,
			PIPE_UNLIMITED_INSTANCES, control ? sizeof(HostOpenReply) : 64 * 1024,
			control ? sizeof(HostOpenRequest) : 64 * 1024, 0, security.attributes()));
		if (!pipe)
		{
			const DWORD error = GetLastError();
			if (error == ERROR_ACCESS_DENIED)
				LogFStatic(L"%s host: another program already holds %s", label, name.c_str());
			else
				LogFStatic(L"%s host: the pipe could not be created (error %lu)", label, error);
		}
		return pipe;
	};
	auto next = createInstance(true);
	if (!next)
		return 2;

	while (control || !stopping.load(std::memory_order_acquire))
	{
		auto pipe = std::move(next);
		winutil::UniqueHandle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
		if (!event)
		{
			LogFStatic(L"%s host: CreateEventW for the pipe connection failed (error %lu)", label, GetLastError());
			return 2;
		}
		OVERLAPPED overlapped = {};
		overlapped.hEvent = event.get();
		bool connected = ConnectNamedPipe(pipe.get(), &overlapped) != FALSE;
		const DWORD connectError = connected ? ERROR_SUCCESS : GetLastError();
		if (connectError == ERROR_PIPE_CONNECTED)
			connected = true;
		else if (!connected && connectError != ERROR_IO_PENDING)
			LogFStatic(L"%s host: the pipe could not accept a connection (error %lu)", label, connectError);
		while (connectError == ERROR_IO_PENDING)
		{
			DWORD transferred = 0;
			const DWORD waited = WaitForSingleObject(event.get(), control ? 1000 : 250);
			if (waited == WAIT_OBJECT_0)
			{
				connected = GetOverlappedResult(pipe.get(), &overlapped, &transferred, FALSE) != FALSE;
				if (!connected)
					LogFStatic(L"%s host: a pipe connection failed (error %lu)", label, GetLastError());
				break;
			}
			if (waited == WAIT_FAILED)
				LogFStatic(L"%s host: wait for the pipe connection failed (error %lu)", label, GetLastError());
			else if (idleExpired && idleExpired())
				stopping.store(true, std::memory_order_release);
			else if (!stopping.load(std::memory_order_acquire))
				continue;

			CancelIoEx(pipe.get(), &overlapped);
			connected = GetOverlappedResult(pipe.get(), &overlapped, &transferred, TRUE) != FALSE;
			if (waited == WAIT_FAILED)
				return 2;
			break;
		}

		// Keep the name owned before either the client or a worker can release this instance.
		if (!stopping.load(std::memory_order_acquire))
			next = createInstance(false);
		if (!control && !next)
			return stopping.load(std::memory_order_acquire) ? 0 : 2;
		if (connected)
		{
			std::wstring refusal;
			if (winutil::pipes::allowHostPipeClient(pipe.get(), refusal))
			{
				if (!serve(pipe))
					return 2;
			}
			else if (!refusal.empty())
				LogFStatic(L"%s", refusal.c_str());
		}
		if (next && handoffs)
			handoffs->fetch_add(1, std::memory_order_release);
		if (pipe)
			DisconnectNamedPipe(pipe.get());
		if (stopping.load(std::memory_order_acquire))
			return 0;
		if (!next)
			return 2;
	}
	return 0;
}
}
