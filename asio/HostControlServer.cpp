/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/HostControlServer.h"

#include <algorithm>
#include <exception>
#include <utility>

#include "asio/HostPipe.h"
#include "services/logging/Logging.h"

namespace eapo::asio
{
	HostActivity::HostActivity() noexcept
	{
		idleSince_.store(GetTickCount64(), std::memory_order_relaxed);
	}

	void HostActivity::started() noexcept
	{
		activeStreams_.fetch_add(1, std::memory_order_acq_rel);
	}

	void HostActivity::finished() noexcept
	{
		idleSince_.store(GetTickCount64(), std::memory_order_release);
		activeStreams_.fetch_sub(1, std::memory_order_acq_rel);
	}

	int HostActivity::activeStreams() const noexcept
	{
		return activeStreams_.load(std::memory_order_acquire);
	}

	ULONGLONG HostActivity::idleSince() const noexcept
	{
		return idleSince_.load(std::memory_order_acquire);
	}

	HostControlServer::HostControlServer(HostControlOptions options, HostActivity& activity, OpenHandler onOpen)
		: options_(std::move(options)), activity_(activity), onOpen_(std::move(onOpen))
	{
		if (options_.endpoint.empty())
			options_.endpoint = HostNames::defaultEndpoint();
		lingerMs_.store((std::min)(options_.lingerMs, maxHostLingerMs), std::memory_order_relaxed);
	}

	HostControlServer::~HostControlServer()
	{
		requestStop();
	}

	void HostControlServer::requestStop() noexcept
	{
		stopping_.store(true, std::memory_order_release);
	}

	HostOpenReply HostControlServer::handleConnection(HANDLE pipe) noexcept
	{
		HostOpenRequest request;
		HostOpenReply reply;
		reply.status = static_cast<uint32_t>(HostOpenStatus::BadRing);
		reply.hostPid = GetCurrentProcessId();
		const ULONGLONG deadline = GetTickCount64() + options_.transferTimeoutMs;
		if (pipeTransfer(pipe, false, &request, sizeof(request), deadline) != ERROR_SUCCESS)
			return reply;
		request.ringName[127] = L'\0';
		request.configPath[259] = L'\0';
		if (request.version != hostProtocolVersion)
			reply.status = static_cast<uint32_t>(HostOpenStatus::BadVersion);
		else if (stopping_.load(std::memory_order_acquire))
			reply.status = static_cast<uint32_t>(HostOpenStatus::ShuttingDown);
		else if (request.ringBytes < eapo::ipc::ringHeaderBytes || request.ringName[0] == L'\0')
			reply.status = static_cast<uint32_t>(HostOpenStatus::BadRing);
		else
		{
			try
			{
				reply = onOpen_(request);
				if (reply.hostPid == 0)
					reply.hostPid = GetCurrentProcessId();
			}
			catch (const std::exception& e)
			{
				LogFStatic(L"ASIO host: control open handler threw a C++ exception: %S", e.what());
				reply.status = static_cast<uint32_t>(HostOpenStatus::BadRing);
				reply.hostPid = GetCurrentProcessId();
			}
			catch (...)
			{
				LogFStatic(L"ASIO host: control open handler threw an exception of unknown type");
				reply.status = static_cast<uint32_t>(HostOpenStatus::BadRing);
				reply.hostPid = GetCurrentProcessId();
			}
		}
		if (reply.status == static_cast<uint32_t>(HostOpenStatus::Accepted))
		{
			const uint32_t requested = (std::min)(request.lingerMs, maxHostLingerMs);
			uint32_t current = lingerMs_.load(std::memory_order_acquire);
			while (requested > current && !lingerMs_.compare_exchange_weak(current, requested, std::memory_order_acq_rel))
			{
			}
		}
		pipeTransfer(pipe, true, &reply, sizeof(reply), deadline);
		FlushFileBuffers(pipe);
		return reply;
	}

	int HostControlServer::run() noexcept
	{
		const std::wstring pipeName = HostNames::pipe(options_.endpoint);
		LogFStatic(L"ASIO host: listening on %s, linger %u ms%s", pipeName.c_str(), lingerMs(),
			options_.resident ? L", resident" : L"");
		const auto expired = [this] {
			return !options_.resident && activity_.activeStreams() == 0
				&& GetTickCount64() - activity_.idleSince() >= lingerMs();
		};
		const int result = serveHostPipe(HostPipe::Control, pipeName, stopping_, [this](winutil::UniqueHandle& pipe) {
			handleConnection(pipe.get());
			return true;
		}, expired, &instanceHandoffs_);
		if (result == 0)
			LogFStatic(L"ASIO host: idle for %u ms, leaving", lingerMs());
		return result;
	}
}
