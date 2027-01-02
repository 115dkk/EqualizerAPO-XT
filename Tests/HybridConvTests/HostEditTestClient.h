/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	A client and an in-process server for the engine host's edit pipe, shared by
	the suites that talk to it.
*/

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../TestHarness.h"
#include "asio/HostEditServer.h"
#include "platform/windows/Win32Resource.h"
#include "vst/winehost/EditWire.h"

namespace test::hostedit
{
using namespace eapo::vst::editwire;
using eapo::asio::HostActivity;
using eapo::asio::HostEditOptions;
using eapo::asio::HostEditServer;
using std::wstring;

inline std::u16string toWire(std::wstring_view text)
{
	static_assert(sizeof(wchar_t) == sizeof(char16_t));
	std::u16string result;
	result.reserve(text.size());
	for (wchar_t unit : text)
		result.push_back(static_cast<char16_t>(unit));
	return result;
}

inline wstring fromWire(std::u16string_view text)
{
	static_assert(sizeof(wchar_t) == sizeof(char16_t));
	wstring result;
	result.reserve(text.size());
	for (char16_t unit : text)
		result.push_back(static_cast<wchar_t>(unit));
	return result;
}

inline bool writeAll(HANDLE pipe, const std::vector<uint8_t>& bytes)
{
	size_t offset = 0;
	while (offset < bytes.size())
	{
		DWORD written = 0;
		if (!WriteFile(pipe, bytes.data() + offset, static_cast<DWORD>(bytes.size() - offset), &written, nullptr)
			|| written == 0)
			return false;
		offset += written;
	}
	return true;
}

inline bool readAll(HANDLE pipe, std::span<uint8_t> bytes)
{
	size_t offset = 0;
	while (offset < bytes.size())
	{
		DWORD read = 0;
		if (!ReadFile(pipe, bytes.data() + offset, static_cast<DWORD>(bytes.size() - offset), &read, nullptr)
			|| read == 0)
			return false;
		offset += read;
	}
	return true;
}

class EditClient
{
public:
	EditClient() = default;
	explicit EditClient(winutil::UniqueHandle pipe) : pipe_(std::move(pipe)) {}
	EditClient(const EditClient&) = delete;
	EditClient& operator=(const EditClient&) = delete;
	EditClient(EditClient&&) noexcept = default;
	EditClient& operator=(EditClient&&) noexcept = default;

	static EditClient connect(const wstring& endpoint)
	{
		const wstring pipeName = L"\\\\.\\pipe\\" + endpoint + L".edit";
		const ULONGLONG deadline = GetTickCount64() + 20000;
		while (GetTickCount64() < deadline)
		{
			winutil::UniqueHandle pipe(CreateFileW(pipeName.c_str(), GENERIC_READ | GENERIC_WRITE,
				0, nullptr, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr));
			if (pipe)
				return EditClient(std::move(pipe));
			WaitNamedPipeW(pipeName.c_str(), 50);
			Sleep(10);
		}
		return EditClient();
	}

	explicit operator bool() const { return static_cast<bool>(pipe_); }
	HANDLE get() const { return pipe_.get(); }
	void close() { pipe_.reset(); }

	bool send(uint32_t kind, std::span<const uint8_t> payload)
	{
		const auto frame = encodeFrame(kind, payload);
		return frame && writeAll(pipe_.get(), *frame);
	}

	std::optional<Frame> receive()
	{
		std::array<uint8_t, frameHeaderBytes> headerBytes{};
		if (!readAll(pipe_.get(), headerBytes))
			return std::nullopt;
		const auto header = decodeFrameHeader(headerBytes);
		if (!header)
			return std::nullopt;
		Frame frame;
		frame.kindOrStatus = header->kindOrStatus;
		frame.payload.resize(header->bytes);
		if (!frame.payload.empty() && !readAll(pipe_.get(), frame.payload))
			return std::nullopt;
		return frame;
	}

	std::optional<Frame> exchange(uint32_t kind, std::span<const uint8_t> payload)
	{
		if (!send(kind, payload))
			return std::nullopt;
		return receive();
	}

private:
	winutil::UniqueHandle pipe_;
};

class EditServerFixture
{
public:
	explicit EditServerFixture(eapo::asio::PanelEnvironment* panels = nullptr, uint32_t frameTimeoutMs = HostEditOptions{}.frameTimeoutMs,
		eapo::asio::HostUiThread* uiThread = nullptr)
		: endpoint(makeEndpoint()), options(makeOptions(endpoint, panels, frameTimeoutMs, uiThread)), server(options, activity),
		thread([this] { result.store(server.run(), std::memory_order_release); })
	{
	}

	~EditServerFixture()
	{
		server.requestStop();
		if (thread.joinable())
			thread.join();
	}

	EditServerFixture(const EditServerFixture&) = delete;
	EditServerFixture& operator=(const EditServerFixture&) = delete;

	EditClient connect() const { return EditClient::connect(endpoint); }

	bool waitForSessions(uint32_t expected, DWORD timeoutMs = 3000)
	{
		const ULONGLONG deadline = GetTickCount64() + timeoutMs;
		while (GetTickCount64() < deadline)
		{
			if (server.activeSessions() == expected)
				return true;
			Sleep(10);
		}
		return server.activeSessions() == expected;
	}

	wstring endpoint;
	HostEditOptions options;
	HostActivity activity;
	HostEditServer server;
	std::atomic<int> result{-1};
	std::thread thread;

private:
	static wstring makeEndpoint()
	{
		static std::atomic<uint32_t> serial{0};
		return L"EAPO.Edit.Tests." + std::to_wstring(GetCurrentProcessId()) + L"."
			+ std::to_wstring(serial.fetch_add(1, std::memory_order_relaxed));
	}

	static HostEditOptions makeOptions(const wstring& endpoint, eapo::asio::PanelEnvironment* panels,
		uint32_t frameTimeoutMs, eapo::asio::HostUiThread* uiThread)
	{
		HostEditOptions value;
		value.endpoint = endpoint;
		value.panels = panels;
		value.frameTimeoutMs = frameTimeoutMs;
		value.uiThread = uiThread;
		return value;
	}
};

inline Frame requireExchange(test::Harness& harness, EditClient& client, uint32_t kind,
	const std::optional<std::vector<uint8_t>>& payload, const char* message)
{
	harness.require(payload.has_value(), std::string(message) + " payload encodes");
	const auto reply = client.exchange(kind, *payload);
	harness.require(reply.has_value(), std::string(message) + " receives a reply");
	return *reply;
}

inline void expectStatus(test::Harness& harness, const Frame& frame, ReplyStatus expected, const char* message)
{
	harness.expectEqual(frame.kindOrStatus, static_cast<uint32_t>(expected), message);
}

inline void hello(test::Harness& harness, EditClient& client)
{
	const Frame reply = requireExchange(harness, client, static_cast<uint32_t>(RequestKind::Hello),
		encodeHelloRequest(), "Hello");
	expectStatus(harness, reply, ReplyStatus::Ok, "Hello succeeds");
	harness.expectEqual(decodeHelloReply(reply.payload).value_or(0), editProtocolVersion,
		"Hello reports the host protocol version");
}

inline void closeSession(test::Harness& harness, EditClient& client)
{
	const Frame reply = requireExchange(harness, client, static_cast<uint32_t>(RequestKind::Close),
		encodeCloseRequest(), "Close");
	expectStatus(harness, reply, ReplyStatus::Ok, "Close succeeds");
	harness.expect(decodeCloseReply(reply.payload), "Close has an empty reply");
	client.close();
}

inline wstring commandText(const wstring& path, const wstring& body = {})
{
	return L"Library \"" + path + L"\"" + body;
}

inline std::vector<Parameter> list(test::Harness& harness, EditClient& client)
{
	const Frame reply = requireExchange(harness, client, static_cast<uint32_t>(RequestKind::List),
		encodeListRequest(), "List");
	expectStatus(harness, reply, ReplyStatus::Ok, "List succeeds");
	const auto parameters = decodeListReply(reply.payload);
	harness.require(parameters.has_value(), "List reply decodes");
	return *parameters;
}

inline EditClient openFixture(test::Harness& harness, EditServerFixture& fixture, const wstring& path,
	const wstring& state, ReplyStatus expected)
{
	EditClient client = fixture.connect();
	harness.require(static_cast<bool>(client), "fixture client connects");
	hello(harness, client);
	OpenRequest request{48000.0, 2, 0, toWire(commandText(path, state))};
	const Frame reply = requireExchange(harness, client, static_cast<uint32_t>(RequestKind::Open),
		encodeOpenRequest(request), "fixture Open");
	expectStatus(harness, reply, expected, "Open reports the fixture outcome");
	return client;
}

inline wstring savedState(test::Harness& harness, EditServerFixture& fixture, const wstring& path)
{
	EditClient client = openFixture(harness, fixture, path, {}, ReplyStatus::Ok);
	const Frame reply = requireExchange(harness, client, static_cast<uint32_t>(RequestKind::Read),
		encodeReadRequest(), "save fixture state");
	expectStatus(harness, reply, ReplyStatus::Ok, "fixture state is available");
	const auto state = decodeReadReply(reply.payload);
	harness.require(state && !state->empty(), "fixture state is not empty");
	closeSession(harness, client);
	return fromWire(*state);
}
}
