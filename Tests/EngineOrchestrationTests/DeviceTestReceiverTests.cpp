/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <chrono>
#include <new>
#include <string>
#include "devices/DeviceTestReceiver.h"
#include "../TestHarness.h"

namespace
{
using namespace std::chrono_literals;

std::wstring pipeName(const wchar_t* suffix)
{
	return L"EngineOrchestrationTests-receiver-" + std::to_wstring(GetCurrentProcessId()) + suffix;
}

winutil::UniqueHandle connectClient(const std::wstring& name, bool wait = true)
{
	const std::wstring full = L"\\\\.\\pipe\\" + name;
	const auto deadline = std::chrono::steady_clock::now() + 2s;
	for (;;)
	{
		auto client = winutil::pipes::openDeviceTestClient(full, true);
		if (client || !wait || std::chrono::steady_clock::now() >= deadline)
			return client;
		Sleep(1);
	}
}

bool send(HANDLE client, const char* text)
{
	DWORD written = 0;
	const DWORD size = static_cast<DWORD>(strlen(text));
	return WriteFile(client, text, size, &written, nullptr) && written == size;
}

std::string receive(ReceiveThread& receiver)
{
	try { return receiver.waitUntil(std::chrono::steady_clock::now() + 2s); }
	catch (const ReceiveException&) { return "receiver failed"; }
}

TEST_CASE(EngineOrchestrationTests, testAReceiverAllocationFailureWakesTheCallerAndReportsAChannelError)
{
	ReceiveThread receiver(pipeName(L"-allocation"), winutil::pipes::userOnlySddl(winutil::pipes::currentUserSid()),
		[] { throw std::bad_alloc(); });
	try
	{
		receiver.waitUntil(std::chrono::steady_clock::now() + 20s);
		harness.expect(false, "a failed receiver must not time out or return data");
	}
	catch (const ReceiveException& error)
	{
		harness.expect(!error.isEmpty(), "the receiver translates allocation failure into a channel error");
	}
}

TEST_CASE(EngineOrchestrationTests, testSecondClientConnectsWhileTheFirstHasNotWritten)
{
	const auto name = pipeName(L"-back-to-back");
	ReceiveThread receiver(name, winutil::pipes::userOnlySddl(winutil::pipes::currentUserSid()));
	auto first = connectClient(name);
	harness.require(static_cast<bool>(first), "first test client connects");
	auto second = connectClient(name, false);
	harness.expect(static_cast<bool>(second), "second client connects without waiting while the first has not written");
	if (second) harness.expect(send(second.get(), "second"), "second client writes its message");
	harness.expect(send(first.get(), "first"), "first client writes its message");
	const auto a = receive(receiver);
	const auto b = second ? receive(receiver) : std::string();
	harness.expect((a == "first" && b == "second") || (a == "second" && b == "first"), "both back-to-back client messages arrive");
}

TEST_CASE(EngineOrchestrationTests, testDisconnectWithoutWritingDoesNotEndTheReceiver)
{
	const auto name = pipeName(L"-disconnect");
	ReceiveThread receiver(name, winutil::pipes::userOnlySddl(winutil::pipes::currentUserSid()));
	auto empty = connectClient(name);
	harness.require(static_cast<bool>(empty), "empty client connects");
	empty.reset();
	auto next = connectClient(name);
	harness.expect(static_cast<bool>(next), "a client after a disconnect still connects");
	if (next) harness.expect(send(next.get(), "after-disconnect"), "following client writes");
	harness.expect(receive(receiver) == "after-disconnect", "a client disconnect is not a receiver failure");
}

// Shutdown uses an event, not a pipe command. The receiver must deliver
// "stop" as data and still accept the next client's message.
TEST_CASE(EngineOrchestrationTests, testStopTextIsJustAnotherClientMessage)
{
	const auto name = pipeName(L"-stop-text");
	ReceiveThread receiver(name, winutil::pipes::userOnlySddl(winutil::pipes::currentUserSid()));
	auto client = connectClient(name);
	harness.require(static_cast<bool>(client), "stop-text client connects");
	harness.expect(send(client.get(), "stop"), "client writes stop text");
	harness.expect(receive(receiver) == "stop", "stop text is delivered rather than ending the receiver");
	client.reset();
	auto next = connectClient(name);
	harness.expect(static_cast<bool>(next), "another client connects after stop text");
	if (next) harness.expect(send(next.get(), "still-running"), "following client writes after stop text");
	harness.expect(receive(receiver) == "still-running", "the receiver survives stop text");
}
TEST_CASE(EngineOrchestrationTests, testEmptyAndOversizedWritesAreCountedAndTheNextMessageArrives)
{
	const auto name = pipeName(L"-bad-reads");
	ReceiveThread receiver(name, winutil::pipes::userOnlySddl(winutil::pipes::currentUserSid()));
	auto empty = connectClient(name);
	harness.require(static_cast<bool>(empty), "zero-byte writer connects");
	DWORD written = 0;
	harness.expect(WriteFile(empty.get(), "", 0, &written, nullptr) != FALSE, "zero-byte write succeeds");
	empty.reset();
	auto oversized = connectClient(name);
	harness.require(static_cast<bool>(oversized), "oversized writer connects");
	DWORD mode = PIPE_WAIT;
	harness.require(SetNamedPipeHandleState(oversized.get(), &mode, nullptr, nullptr) != FALSE, "test writer waits for the oversized read");
	const std::string large(2048, 'x');
	harness.expect(WriteFile(oversized.get(), large.data(), static_cast<DWORD>(large.size()), &written, nullptr) != FALSE,
		"a message larger than the read buffer is written");
	harness.expectEqual(written, DWORD(2048), "the oversized message is actually accepted by the pipe");
	auto valid = connectClient(name);
	harness.require(static_cast<bool>(valid), "valid writer connects after bad reads");
	harness.expect(send(valid.get(), "valid"), "valid message is written");
	harness.expect(receive(receiver) == "valid", "empty and oversized reads do not replace the valid message");
	const auto deadline = std::chrono::steady_clock::now() + 2s;
	while (receiver.failedClients() < 2 && std::chrono::steady_clock::now() < deadline)
		Sleep(1);
	harness.expectEqual(receiver.failedClients(), 2u, "empty writer disconnect and oversized read are counted separately");
}

TEST_CASE(EngineOrchestrationTests, testCancellationStopsPendingConnectsAndStalledReads)
{
	const auto name = pipeName(L"-cancel");
	ReceiveThread receiver(name, winutil::pipes::userOnlySddl(winutil::pipes::currentUserSid()));
	auto stalled = connectClient(name);
	harness.require(static_cast<bool>(stalled), "stalled writer connects");
	const auto before = std::chrono::steady_clock::now();
	receiver.stop();
	harness.expect(std::chrono::steady_clock::now() - before < 5s, "cancellation joins with stalled and waiting clients inside the shutdown budget");
}

}
