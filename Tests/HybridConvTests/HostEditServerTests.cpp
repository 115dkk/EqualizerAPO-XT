/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Integration coverage for the real byte-mode edit pipe. Every server uses a
	test-only endpoint and loads the repository's deterministic VST2/VST3 fixtures.
*/

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../TestHarness.h"
#include "Tests/LowIntegrityPipeClient.h"
#include "Tests/Vst3Bundle.h"
#include "Vst3ModuleFault.h"
#include "Tests/TestVst3Plugin/TestVst3Protocol.h"
#include "asio/HostEditServer.h"
#include "filters/VSTPluginCommand.h"
#include "platform/windows/WindowsPath.h"
#include "vst/winehost/EditWire.h"

namespace
{
using namespace eapo::vst::editwire;
using eapo::asio::HostActivity;
using eapo::asio::HostEditOptions;
using eapo::asio::HostEditServer;
using std::wstring;

std::u16string toWire(std::wstring_view text)
{
	static_assert(sizeof(wchar_t) == sizeof(char16_t));
	std::u16string result;
	result.reserve(text.size());
	for (wchar_t unit : text)
		result.push_back(static_cast<char16_t>(unit));
	return result;
}

wstring fromWire(std::u16string_view text)
{
	static_assert(sizeof(wchar_t) == sizeof(char16_t));
	wstring result;
	result.reserve(text.size());
	for (char16_t unit : text)
		result.push_back(static_cast<wchar_t>(unit));
	return result;
}

bool writeAll(HANDLE pipe, const std::vector<uint8_t>& bytes)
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

bool readAll(HANDLE pipe, std::span<uint8_t> bytes)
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
	EditServerFixture()
		: endpoint(makeEndpoint()), options(makeOptions(endpoint)), server(options, activity),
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

	static HostEditOptions makeOptions(const wstring& endpoint)
	{
		HostEditOptions value;
		value.endpoint = endpoint;
		return value;
	}
};

Frame requireExchange(test::Harness& harness, EditClient& client, uint32_t kind,
	const std::optional<std::vector<uint8_t>>& payload, const char* message)
{
	harness.require(payload.has_value(), std::string(message) + " payload encodes");
	const auto reply = client.exchange(kind, *payload);
	harness.require(reply.has_value(), std::string(message) + " receives a reply");
	return *reply;
}

void expectStatus(test::Harness& harness, const Frame& frame, ReplyStatus expected, const char* message)
{
	harness.expectEqual(frame.kindOrStatus, static_cast<uint32_t>(expected), message);
}

void hello(test::Harness& harness, EditClient& client)
{
	const Frame reply = requireExchange(harness, client, static_cast<uint32_t>(RequestKind::Hello),
		encodeHelloRequest(), "Hello");
	expectStatus(harness, reply, ReplyStatus::Ok, "Hello succeeds");
	harness.expectEqual(decodeHelloReply(reply.payload).value_or(0), editProtocolVersion,
		"Hello reports the host protocol version");
}

void closeSession(test::Harness& harness, EditClient& client)
{
	const Frame reply = requireExchange(harness, client, static_cast<uint32_t>(RequestKind::Close),
		encodeCloseRequest(), "Close");
	expectStatus(harness, reply, ReplyStatus::Ok, "Close succeeds");
	harness.expect(decodeCloseReply(reply.payload), "Close has an empty reply");
	client.close();
}

wstring commandText(const wstring& path, const wstring& body = {})
{
	return L"Library \"" + path + L"\"" + body;
}

std::vector<Parameter> list(test::Harness& harness, EditClient& client)
{
	const Frame reply = requireExchange(harness, client, static_cast<uint32_t>(RequestKind::List),
		encodeListRequest(), "List");
	expectStatus(harness, reply, ReplyStatus::Ok, "List succeeds");
	const auto parameters = decodeListReply(reply.payload);
	harness.require(parameters.has_value(), "List reply decodes");
	return *parameters;
}

void exercisePlugin(test::Harness& harness, EditServerFixture& fixture, const wstring& path,
	std::u16string_view expectedName, uint32_t expectedGainId, size_t expectedParameterCount)
{
	EditClient client = fixture.connect();
	harness.require(static_cast<bool>(client), "edit client connects to the test endpoint");
	hello(harness, client);

	OpenRequest open;
	open.sampleRate = 48000.0;
	open.channels = 2;
	open.parameters = toWire(commandText(path));
	Frame openReply = requireExchange(harness, client, static_cast<uint32_t>(RequestKind::Open),
		encodeOpenRequest(open), "Open");
	expectStatus(harness, openReply, ReplyStatus::Ok, "fixture opens");
	harness.expect(decodeOpenReply(openReply.payload) == expectedName, "Open reports the fixture name");

	const std::vector<Parameter> parameters = list(harness, client);
	harness.expectEqual(parameters.size(), expectedParameterCount, "List reports the fixture parameter count");
	const auto gain = std::find_if(parameters.begin(), parameters.end(), [](const Parameter& parameter) {
		return parameter.name == u"Gain";
	});
	harness.require(gain != parameters.end(), "List contains the Gain parameter");
	harness.expect(gain->id == expectedGainId && (gain->flags & parameterFlagWritable) != 0,
		"Gain has the fixture's stable id and is writable");

	Frame setReply = requireExchange(harness, client, static_cast<uint32_t>(RequestKind::Set),
		encodeSetRequest({gain->id, 0.37}), "Set");
	expectStatus(harness, setReply, ReplyStatus::Ok, "Set succeeds");
	const auto changed = decodeSetReply(setReply.payload);
	harness.require(changed.has_value(), "Set reply decodes");
	harness.expectNear(changed->value, 0.37, 1.0e-6, "Set reports the value held by the plug-in");
	if (expectedGainId == 100)
		harness.expect(changed->display == u"0.37", "VST3 Set returns the plug-in's display text");

	Frame readReply = requireExchange(harness, client, static_cast<uint32_t>(RequestKind::Read),
		encodeReadRequest(), "Read");
	expectStatus(harness, readReply, ReplyStatus::Ok, "Read succeeds");
	const auto bodyText = decodeReadReply(readReply.payload);
	harness.require(bodyText.has_value(), "Read reply decodes");
	const wstring body = fromWire(*bodyText);
	const VSTPluginCommand parsed = VSTPluginCommand::parse(commandText(path, body));
	harness.expect(parsed.valid && !parsed.chunkData.empty(), "Read body parses and carries the fixture ChunkData");
	closeSession(harness, client);

	EditClient restored = fixture.connect();
	harness.require(static_cast<bool>(restored), "a second edit session connects");
	hello(harness, restored);
	open.parameters = toWire(commandText(path, body));
	openReply = requireExchange(harness, restored, static_cast<uint32_t>(RequestKind::Open),
		encodeOpenRequest(open), "restored Open");
	expectStatus(harness, openReply, ReplyStatus::Ok, "read-back state opens in a new session");
	const std::vector<Parameter> restoredParameters = list(harness, restored);
	const auto restoredGain = std::find_if(restoredParameters.begin(), restoredParameters.end(),
		[expectedGainId](const Parameter& parameter) { return parameter.id == expectedGainId; });
	harness.require(restoredGain != restoredParameters.end(), "restored List contains Gain");
	harness.expectNear(restoredGain->value, 0.37, 1.0e-6, "new instance restores the changed value");
	closeSession(harness, restored);
}

TEST_CASE(HostEditServerTests, fixturesListSetReadAndRestoreOverTheRealPipe)
{
	EditServerFixture fixture;
	const wstring directory = pathutil::exeDirectory();
	const wstring vst2 = directory + L"\\TestVst2Plugin.dll";
	const wstring vst3 = test::prepareVst3Bundle(directory, L"TestVst3PluginModule.vst3",
		L"HostEditTestBundle.vst3", L"TestVst3Plugin.vst3");
	harness.require(GetFileAttributesW(vst2.c_str()) != INVALID_FILE_ATTRIBUTES, "VST2 fixture is staged");
	harness.require(!vst3.empty(), "VST3 fixture bundle is assembled");

	exercisePlugin(harness, fixture, vst2, u"TestVst2Plugin", 0, 2);
	exercisePlugin(harness, fixture, vst3, u"TestVst3Plugin", 100, 1);
	harness.expect(fixture.waitForSessions(0), "all successful sessions release their host activity");
}

EditClient openFixture(test::Harness& harness, EditServerFixture& fixture, const wstring& path,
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

wstring savedState(test::Harness& harness, EditServerFixture& fixture, const wstring& path)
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

TEST_CASE(HostEditServerTests, openRetriesModuleRefusalsButNotFaults)
{
	EditServerFixture fixture;
	EditClient client = fixture.connect();
	harness.require(static_cast<bool>(client), "module fault client connects");
	hello(harness, client);
	test::checkModuleQuarantine(harness, L"Open-", [&](const wstring& bundle) {
		const OpenRequest request{48000.0, 2, 0, toWire(commandText(bundle))};
		expectStatus(harness, requireExchange(harness, client, static_cast<uint32_t>(RequestKind::Open),
			encodeOpenRequest(request), "module Open"), ReplyStatus::PluginFailed, "Open reports module failure");
	});
	closeSession(harness, client);
}

#ifndef __SANITIZE_ADDRESS__
TEST_CASE(HostEditServerTests, openSkipsAStateThatFaultedDuringTheNameQuery)
{
	EditServerFixture fixture;
	const wstring path = pathutil::exeDirectory() + L"\\TestVst2Plugin.dll";
	SetEnvironmentVariableW(L"EAPO_TEST_VST_METADATA", L"name-query");
	EditClient client = openFixture(harness, fixture, path, L" Gain 0.375", ReplyStatus::PluginFailed);
	SetEnvironmentVariableW(L"EAPO_TEST_VST_METADATA", nullptr);
	const auto open = [&](const wstring& state) {
		return requireExchange(harness, client, static_cast<uint32_t>(RequestKind::Open),
			encodeOpenRequest({48000.0, 2, 0, toWire(commandText(path, state))}), "retry Open");
	};
	expectStatus(harness, open(L" Gain 0.375"), ReplyStatus::PluginFailed, "the same Open is quarantined");
	expectStatus(harness, open(L" Gain 0.25"), ReplyStatus::Ok, "changed Open state permits a retry");
	closeSession(harness, client);
}

TEST_CASE(HostEditServerTests, faultsDuringRestoreAndSetLeaveTheServerAvailable)
{
	EditServerFixture fixture;
	const wstring directory = pathutil::exeDirectory();
	const wstring normal = test::prepareVst3Bundle(directory, L"TestVst3PluginModule.vst3",
		L"EditHealthy.vst3", L"TestVst3Plugin.vst3");
	harness.require(!normal.empty(), "normal edit bundle is assembled");
	const wstring state = savedState(harness, fixture, normal);
	for (const wchar_t* mode : {testvst3::mode::faultState, testvst3::mode::faultActive})
	{
		const wstring path = test::prepareVst3Bundle(directory, L"TestVst3PluginModule.vst3",
			(wstring(L"Edit-") + mode).c_str(), mode);
		harness.require(!path.empty(), "faulting edit bundle is assembled");
		const bool duringSet = mode == testvst3::mode::faultActive;
		EditClient failed = openFixture(harness, fixture, path, state,
			duringSet ? ReplyStatus::Ok : ReplyStatus::PluginFailed);
		if (duringSet)
		{
			const Frame reply = requireExchange(harness, failed, static_cast<uint32_t>(RequestKind::Set),
				encodeSetRequest({100, 0.37}), "Set with a fault in setActive");
			expectStatus(harness, reply, ReplyStatus::PluginFailed, "parameter flush fault fails Set");
		}
		const Frame read = requireExchange(harness, failed, static_cast<uint32_t>(RequestKind::Read),
			encodeReadRequest(), "Read after fault");
		expectStatus(harness, read, ReplyStatus::NotOpen, "the faulted instance is no longer accessible");
		const OpenRequest retry{48000.0, 2, 0, toWire(commandText(path, state))};
		expectStatus(harness, requireExchange(harness, failed, static_cast<uint32_t>(RequestKind::Open),
			encodeOpenRequest(retry), "repeat Open"), ReplyStatus::PluginFailed, "a fault blocks the same Open");
		closeSession(harness, failed);
		EditClient healthy = openFixture(harness, fixture, normal, state, ReplyStatus::Ok);
		closeSession(harness, healthy);
	}
}
#endif

TEST_CASE(HostEditServerTests, openPreparesProcessingBeforeRestoringSavedState)
{
	EditServerFixture fixture;
	const wstring directory = pathutil::exeDirectory();
	const wstring normal = test::prepareVst3Bundle(directory, L"TestVst3PluginModule.vst3",
		L"EditSave.vst3", L"TestVst3Plugin.vst3");
	const wstring path = test::prepareVst3Bundle(directory, L"TestVst3PluginModule.vst3",
		L"EditOrder.vst3", testvst3::mode::panelOrder);
	harness.require(!normal.empty() && !path.empty(), "edit order fixtures are assembled");
	EditClient client = openFixture(harness, fixture, path, savedState(harness, fixture, normal), ReplyStatus::Ok);
	const wstring module = test::vst3BundleModulePath(path, testvst3::mode::panelOrder);
	const auto readCalls = reinterpret_cast<testvst3::ReadPanelCalls>(
		GetProcAddress(GetModuleHandleW(module.c_str()), testvst3::panelCallsExport));
	harness.require(readCalls != nullptr, "edit fixture records the processing calls");
	testvst3::PanelCalls calls;
	readCalls(&calls);
	harness.expectEqual(calls.sequence, 12u, "setupProcessing precedes setState during Open");
	closeSession(harness, client);
}

TEST_CASE(HostEditServerTests, beforeHelloTheServerRejectsAnOversizedHeaderWithoutWaitingForItsPayload)
{
	EditServerFixture fixture;
	EditClient client = fixture.connect();
	harness.require(static_cast<bool>(client), "pre-Hello client connects");
	std::vector<uint8_t> header(frameHeaderBytes, 0);
	header[0] = static_cast<uint8_t>(RequestKind::Open);
	header[4] = 5; // Hello contains just a four-byte version.
	harness.require(writeAll(client.get(), header), "only the header is sent");
	const auto reply = client.receive();
	harness.require(reply.has_value(), "pre-Hello size violation gets a reply without a payload");
	expectStatus(harness, *reply, ReplyStatus::BadRequest, "pre-Hello payload over four bytes is refused");
	client.close();
	EditClient next = fixture.connect();
	hello(harness, next);
	closeSession(harness, next);
}

TEST_CASE(HostEditServerTests, theEditServerRefusesLowerIntegrityAndStillAnswersANormalClient)
{
	EditServerFixture fixture;
	const wstring name = eapo::asio::HostNames::pipe(fixture.endpoint) + L".edit";
	const ULONGLONG deadline = GetTickCount64() + 20000;
	while (!WaitNamedPipeW(name.c_str(), 20) && GetTickCount64() < deadline)
		Sleep(10);
	const auto payload = encodeHelloRequest();
	harness.require(payload.has_value(), "the low-integrity client's Hello payload encodes");
	auto frame = encodeFrame(static_cast<uint32_t>(RequestKind::Hello), *payload);
	harness.require(frame.has_value(), "the low-integrity client's Hello encodes");
	const auto low = test::tryLowIntegrityPipe(name, frame->data(), static_cast<DWORD>(frame->size()));
	harness.expect(low.disconnected(), "the edit server closes without replying to Low: open " + std::to_string(low.openError)
		+ ", exchange " + std::to_string(low.exchangeError) + ", read-only " + std::to_string(low.readOnly));
	EditClient normal = fixture.connect();
	hello(harness, normal);
	closeSession(harness, normal);
}

TEST_CASE(HostEditServerTests, theEditServerAnswersALegacyClientButRefusesALowProcess)
{
	EditServerFixture fixture;
	const wstring name = eapo::asio::HostNames::pipe(fixture.endpoint) + L".edit";
	const ULONGLONG deadline = GetTickCount64() + 20000;
	while (!WaitNamedPipeW(name.c_str(), 20) && GetTickCount64() < deadline)
		Sleep(10);
	harness.expectEqual(test::tryLowIntegrityPipeChild(name), 0ul, "the edit server disconnects a Low process without SQOS");
	harness.expectEqual(test::tryLowIntegrityPipeChild(name, true), 0ul, "the edit server disconnects a process it cannot query");
	EditClient legacy(winutil::UniqueHandle(CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE,
		0, nullptr, OPEN_EXISTING, 0, nullptr)));
	harness.require(static_cast<bool>(legacy), "the legacy edit client connects without SQOS");
	hello(harness, legacy);
	closeSession(harness, legacy);
}

TEST_CASE(HostEditServerTests, anotherClientCanConnectWhileTheServerFinishesARefusal)
{
	EditServerFixture fixture;
	std::array<EditClient, 4> held;
	for (EditClient& client : held)
	{
		client = fixture.connect();
		hello(harness, client);
	}
	// The accept thread waits for this client to close after its refusal.
	// Free a worker while the thread is there and connect without retrying.
	EditClient refused = fixture.connect();
	const auto reply = refused.receive();
	harness.require(reply && reply->kindOrStatus == static_cast<uint32_t>(ReplyStatus::BadRequest),
		"the fifth client receives the session limit refusal");
	closeSession(harness, held.back());
	harness.require(fixture.waitForSessions(3, 20000), "three sessions remain active");
	const wstring name = eapo::asio::HostNames::pipe(fixture.endpoint) + L".edit";
	EditClient next(winutil::UniqueHandle(CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE,
		0, nullptr, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr)));
	const DWORD error = next ? ERROR_SUCCESS : GetLastError();
	const bool connected = static_cast<bool>(next);
	next.close(); // Leave before the accept thread calls ConnectNamedPipe.
	refused.close();
	harness.require(connected, "a new client connects on its first try, error " + std::to_string(error));
	EditClient normal = fixture.connect();
	harness.require(static_cast<bool>(normal), "the server still accepts clients after the early close");
	hello(harness, normal);
	closeSession(harness, normal);
}

TEST_CASE(HostEditServerTests, protocolFailuresStayBoundedAndDoNotStopTheServer)
{
	EditServerFixture fixture;

	EditClient beforeOpen = fixture.connect();
	harness.require(static_cast<bool>(beforeOpen), "Set-before-Open client connects");
	hello(harness, beforeOpen);
	Frame reply = requireExchange(harness, beforeOpen, static_cast<uint32_t>(RequestKind::Set),
		encodeSetRequest({0, 0.5}), "Set before Open");
	expectStatus(harness, reply, ReplyStatus::NotOpen, "Set before Open is refused");
	reply = requireExchange(harness, beforeOpen, 999, encodeEmptyPayload(), "unknown request");
	expectStatus(harness, reply, ReplyStatus::BadRequest, "unknown request kind is refused");
	closeSession(harness, beforeOpen);

	EditClient missing = fixture.connect();
	harness.require(static_cast<bool>(missing), "missing-file client connects");
	hello(harness, missing);
	OpenRequest missingOpen{48000.0, 2, 0,
		toWire(commandText(pathutil::exeDirectory() + L"\\NoSuchEditPlugin.dll"))};
	reply = requireExchange(harness, missing, static_cast<uint32_t>(RequestKind::Open),
		encodeOpenRequest(missingOpen), "missing Open");
	expectStatus(harness, reply, ReplyStatus::PluginFailed, "missing plug-in reports PluginFailed");
	closeSession(harness, missing);

	EditClient oversized = fixture.connect();
	harness.require(static_cast<bool>(oversized), "oversized-frame client connects");
	std::vector<uint8_t> oversizedHeader(frameHeaderBytes, 0);
	oversizedHeader[0] = static_cast<uint8_t>(RequestKind::Hello);
	const uint32_t tooLarge = maxEditPayload + 1;
	for (unsigned byte = 0; byte < 4; ++byte)
		oversizedHeader[4 + byte] = static_cast<uint8_t>(tooLarge >> (byte * 8));
	harness.require(writeAll(oversized.get(), oversizedHeader), "oversized header is sent");
	const auto oversizedReply = oversized.receive();
	harness.require(oversizedReply.has_value(), "oversized frame gets a reply");
	expectStatus(harness, *oversizedReply, ReplyStatus::BadRequest, "frame over the cap is refused");
	oversized.close();

	EditClient vanished = fixture.connect();
	harness.require(static_cast<bool>(vanished), "mid-frame client connects");
	hello(harness, vanished);
	std::vector<uint8_t> partialHeader(frameHeaderBytes, 0);
	partialHeader[0] = static_cast<uint8_t>(RequestKind::Open);
	partialHeader[4] = 16;
	harness.require(writeAll(vanished.get(), partialHeader), "partial frame header is sent");
	std::vector<uint8_t> oneByte = {0};
	harness.require(writeAll(vanished.get(), oneByte), "one payload byte is sent");
	vanished.close();
	harness.require(fixture.waitForSessions(0), "vanishing mid-frame releases its session");
	EditClient afterVanish = fixture.connect();
	harness.require(static_cast<bool>(afterVanish), "server accepts a client after a mid-frame disconnect");
	hello(harness, afterVanish);
	closeSession(harness, afterVanish);

	std::array<EditClient, 4> held;
	for (EditClient& client : held)
	{
		client = fixture.connect();
		harness.require(static_cast<bool>(client), "one of four held sessions connects");
		hello(harness, client);
	}
	harness.require(fixture.waitForSessions(4), "four edit sessions remain active");
	EditClient fifth = fixture.connect();
	harness.require(static_cast<bool>(fifth), "fifth client reaches the server");
	const auto fifthReply = fifth.receive();
	harness.require(fifthReply.has_value(), "fifth client receives an immediate reply");
	expectStatus(harness, *fifthReply, ReplyStatus::BadRequest, "fifth session is refused");
	fifth.close();
	for (EditClient& client : held)
		closeSession(harness, client);
	harness.expect(fixture.waitForSessions(0), "the four held sessions all release");
}
}
