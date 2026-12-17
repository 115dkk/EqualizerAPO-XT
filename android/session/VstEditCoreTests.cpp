// SPDX-License-Identifier: GPL-2.0-or-later
#include "VstEditCore.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "SubwooferRouting/Json.h"
#ifdef EAPO_VST_WINE_HOST
#include "vst/winehost/HostEditClient.h"
#endif

using eapo::session::VstEditClient;
using eapo::session::VstEditClientFactory;
using eapo::session::VstEditCore;
using namespace eapo::vst::editwire;

namespace
{
void require(bool condition, const char* message)
{
	if (!condition) throw std::runtime_error(message);
}

uint32_t u32(std::span<const uint8_t> bytes)
{
	require(bytes.size() >= 4, "Reply is shorter than a status");
	uint32_t value = 0;
	for (unsigned index = 0; index < 4; ++index)
		value |= static_cast<uint32_t>(bytes[index]) << (index * 8);
	return value;
}

uint64_t u64(std::span<const uint8_t> bytes)
{
	require(bytes.size() >= 8, "Reply is shorter than a handle");
	uint64_t value = 0;
	for (unsigned index = 0; index < 8; ++index)
		value |= static_cast<uint64_t>(bytes[index]) << (index * 8);
	return value;
}

ReplyStatus status(const std::vector<uint8_t>& reply)
{
	return static_cast<ReplyStatus>(u32(reply));
}

uint64_t openedHandle(const std::vector<uint8_t>& reply, std::u16string_view expectedName = u"Fake")
{
	require(status(reply) == ReplyStatus::Ok && reply.size() >= 12, "Open did not return Ok and a handle");
	const uint64_t handle = u64(std::span(reply).subspan(4, 8));
	const auto name = decodeOpenReply(std::span(reply).subspan(12));
	require(handle != 0 && name && *name == expectedName, "Open reply did not decode");
	return handle;
}

struct Script
{
	std::u16string name = u"Fake";
	std::vector<Parameter> parameters{{7, parameterFlagWritable, 0.1, u"Gain", u"dB", u"-3 dB"}};
	SetReply setReply{0.4, u"40 %"};
	std::u16string body = u" Gain 0.4";
	std::optional<ReplyStatus> openFailure;
	std::optional<ReplyStatus> listFailure;
	bool listTransportFailure = false;
	std::vector<unsigned> closed;
	std::vector<uint32_t> setIds;
	std::vector<double> setValues;
	std::wstring openedLibrary;
	std::wstring openedBody;
	double openedRate = 0;
	uint32_t openedChannels = 0;
	unsigned made = 0;
	std::function<void(unsigned)> onOpen;
};

class FakeClient final : public VstEditClient
{
public:
	FakeClient(std::shared_ptr<Script> script, unsigned identity)
		: script(std::move(script)), identity(identity) {}

	std::u16string open(const std::wstring& library, const std::wstring& body,
		double sampleRate, uint32_t channels) override
	{
		script->openedLibrary = library;
		script->openedBody = body;
		script->openedRate = sampleRate;
		script->openedChannels = channels;
		if (script->onOpen) script->onOpen(identity);
		if (script->openFailure)
		{
#ifdef EAPO_VST_WINE_HOST
			throw eapo::vst::winehost::HostEditError(*script->openFailure, "open refused");
#else
			throw std::runtime_error("open refused");
#endif
		}
		return script->name;
	}

	std::vector<Parameter> list() override
	{
		if (script->listFailure)
		{
#ifdef EAPO_VST_WINE_HOST
			throw eapo::vst::winehost::HostEditError(*script->listFailure, "list refused");
#else
			throw std::runtime_error("list refused");
#endif
		}
		if (script->listTransportFailure)
			throw std::runtime_error("relay gone");
		return script->parameters;
	}

	SetReply set(uint32_t id, double normalized) override
	{
		script->setIds.push_back(id);
		script->setValues.push_back(normalized);
		SetReply result = script->setReply;
		result.value = normalized;
		return result;
	}

	std::u16string read() override { return script->body; }

	void close() noexcept override
	{
		if (!closed)
		{
			script->closed.push_back(identity);
			closed = true;
		}
	}

private:
	std::shared_ptr<Script> script;
	unsigned identity;
	bool closed = false;
};

VstEditClientFactory factory(const std::shared_ptr<Script>& script)
{
	return [script] {
		const unsigned identity = ++script->made;
		return std::make_unique<FakeClient>(script, identity);
	};
}

void openAndPassThrough()
{
	auto script = std::make_shared<Script>();
	int64_t now = 10;
	VstEditCore core(factory(script), [&] { return now; });
	const auto opened = core.open(L"/plugins/test.dll", L" Gain 0.1", 44100, 6);
	const uint64_t handle = openedHandle(opened);
	require(script->openedLibrary == L"/plugins/test.dll" && script->openedBody == L" Gain 0.1"
		&& script->openedRate == 44100 && script->openedChannels == 6, "Open arguments did not reach the client");

	const auto listed = core.list(handle);
	require(status(listed) == ReplyStatus::Ok, "List did not return Ok");
	const auto parameters = decodeListReply(std::span(listed).subspan(4));
	require(parameters && *parameters == script->parameters, "List payload did not pass through");

	const auto changed = core.set(handle, 0xf1234567u, 0.625);
	require(status(changed) == ReplyStatus::Ok, "Set did not return Ok");
	const auto setResult = decodeSetReply(std::span(changed).subspan(4));
	require(setResult && setResult->value == 0.625 && setResult->display == u"40 %",
		"Set payload did not pass through");
	require(script->setIds == std::vector<uint32_t>{0xf1234567u}
		&& script->setValues == std::vector<double>{0.625}, "Set arguments did not reach the client");

	const auto read = core.read(handle);
	require(status(read) == ReplyStatus::Ok, "Read did not return Ok");
	const auto body = decodeReadReply(std::span(read).subspan(4));
	require(body && *body == script->body, "Read payload did not pass through");
}

void startingSessionDoesNotBlockChangesOrSweep()
{
	using namespace std::chrono_literals;
	auto script = std::make_shared<Script>();
	VstEditCore core(factory(script), [] { return int64_t{0}; }, VstEditCore::Limits(3));
	const auto first = openedHandle(core.open(L"ready", L"", 48000, 2));
	std::promise<void> entered;
	std::promise<void> release;
	auto resume = release.get_future();
	script->onOpen = [&](unsigned identity) {
		if (identity == 2)
		{
			entered.set_value();
			require(resume.wait_for(20s) == std::future_status::ready, "Open release timed out");
		}
	};
	auto start = [&] { return core.open(L"other", L"", 48000, 2); };
	auto pending = std::async(std::launch::async, start);
	if (entered.get_future().wait_for(20s) != std::future_status::ready)
	{
		release.set_value();
		throw std::runtime_error("The scripted Open did not start");
	}
	auto sameLibrary = std::async(std::launch::async, start);
	auto other = std::async(std::launch::async, [&] {
		const auto changed = core.set(first, 7, 0.75);
		const auto value = decodeSetReply(std::span(changed).subspan(4));
		return status(changed) == ReplyStatus::Ok && value && value->value == 0.75
			&& core.sweep() == 1 && status(core.list(first + 1)) == ReplyStatus::NotOpen;
	});
	const bool ready = other.wait_for(20s) == std::future_status::ready;
	release.set_value();
	const auto second = openedHandle(pending.get());
	require(ready && other.get(), "Set and sweep must finish before the blocked Open is released");
	// Open takes no handle: even the same library gets a distinct session.
	const auto third = openedHandle(sameLibrary.get());
	require(second == first + 1 && third == second + 1 && script->made == 3 && core.sweep() == 3,
		"A pending handle was reused or an extra host was started");
}

void unknownHandleAndIdempotentClose()
{
	auto script = std::make_shared<Script>();
	VstEditCore core(factory(script), [] { return int64_t{0}; });
	const auto missing = core.list(99);
	require(status(missing) == ReplyStatus::NotOpen, "Unknown handle did not return NotOpen");
	const auto message = decodeFailure(std::span(missing).subspan(4));
	require(message && *message == u"The edit session has closed", "Unknown handle message changed");
	require(status(core.close(99)) == ReplyStatus::Ok, "Closing an unknown handle was not idempotent");
	const uint64_t handle = openedHandle(core.open(L"x", L"", 48000, 2));
	require(status(core.close(handle)) == ReplyStatus::Ok && status(core.close(handle)) == ReplyStatus::Ok,
		"Repeated close did not return Ok");
	require(script->closed == std::vector<unsigned>{1}, "A session was not closed exactly once");
}

#ifdef EAPO_VST_WINE_HOST
void hostStatusPassesThrough()
{
	auto script = std::make_shared<Script>();
	VstEditCore core(factory(script), [] { return int64_t{0}; });
	const uint64_t handle = openedHandle(core.open(L"x", L"", 48000, 2));
	script->listFailure = ReplyStatus::BadRequest;
	const auto failed = core.list(handle);
	require(status(failed) == ReplyStatus::BadRequest, "HostEditError status did not pass through");
	const auto message = decodeFailure(std::span(failed).subspan(4));
	require(message && *message == u"list refused", "HostEditError message did not pass through");
	script->listFailure.reset();
	require(status(core.list(handle)) == ReplyStatus::Ok, "Non-NotOpen refusal removed the session");

	script->listFailure = ReplyStatus::NotOpen;
	require(status(core.list(handle)) == ReplyStatus::NotOpen, "NotOpen refusal did not pass through");
	script->listFailure.reset();
	require(status(core.list(handle)) == ReplyStatus::NotOpen, "NotOpen refusal did not remove the session");
}
#endif

void transportFailureRemovesSession()
{
	auto script = std::make_shared<Script>();
	VstEditCore core(factory(script), [] { return int64_t{0}; });
	const uint64_t handle = openedHandle(core.open(L"x", L"", 48000, 2));
	script->listTransportFailure = true;
	const auto failed = core.list(handle);
	require(status(failed) == ReplyStatus::PluginFailed, "Transport failure did not become PluginFailed");
	const auto message = decodeFailure(std::span(failed).subspan(4));
	require(message && *message == u"relay gone", "Transport failure message did not pass through");
	require(status(core.list(handle)) == ReplyStatus::NotOpen, "Transport failure did not remove the session");
	require(script->closed == std::vector<unsigned>{1}, "Transport failure did not close the client");
}

void thirdOpenEvictsLeastRecentlyUsed()
{
	auto script = std::make_shared<Script>();
	int64_t now = 0;
	VstEditCore core(factory(script), [&] { return now; });
	const uint64_t first = openedHandle(core.open(L"one", L"", 48000, 2));
	++now;
	const uint64_t second = openedHandle(core.open(L"two", L"", 48000, 2));
	++now;
	require(status(core.read(first)) == ReplyStatus::Ok, "Could not touch the first session");
	++now;
	const uint64_t third = openedHandle(core.open(L"three", L"", 48000, 2));
	require(third > second && script->closed == std::vector<unsigned>{2}, "Third open did not close the LRU client");
	require(status(core.list(second)) == ReplyStatus::NotOpen && status(core.list(first)) == ReplyStatus::Ok,
		"LRU eviction removed the wrong handle");
}

void sweepUsesStrictIdleLimit()
{
	auto script = std::make_shared<Script>();
	int64_t now = 100;
	VstEditCore core(factory(script), [&] { return now; }, VstEditCore::Limits(2, 50));
	const uint64_t handle = openedHandle(core.open(L"x", L"", 48000, 2));
	now = 150;
	require(core.sweep() == 1, "Sweep closed a session exactly at the idle limit");
	now = 151;
	require(core.sweep() == 0 && script->closed == std::vector<unsigned>{1},
		"Sweep did not close a session beyond the idle limit");
	require(status(core.read(handle)) == ReplyStatus::NotOpen, "Swept handle remained usable");
}

void nullFactoryIsUnsupported()
{
	VstEditCore absent({}, [] { return int64_t{0}; });
	const auto missing = absent.open(L"x", L"", 48000, 2);
	require(status(missing) == ReplyStatus::Unsupported, "Missing factory did not return Unsupported");
	const auto message = decodeFailure(std::span(missing).subspan(4));
	require(message && *message == u"Windows plug-ins are not part of this build",
		"Unsupported build message changed");
	VstEditCore returnedNull([] { return std::unique_ptr<VstEditClient>(); }, [] { return int64_t{0}; });
	require(status(returnedNull.open(L"x", L"", 48000, 2)) == ReplyStatus::Unsupported,
		"Factory nullptr did not return Unsupported");
}

void selfTestSelectsWritableParameter()
{
	auto script = std::make_shared<Script>();
	script->name = u"시험 VST";
	script->parameters = {
		{10, parameterFlagWritable | parameterFlagHidden, 0.0, u"Hidden", u"", u""},
		{11, parameterFlagWritable | parameterFlagReadOnly, 0.0, u"Read only", u"", u""},
		{12, parameterFlagWritable, 0.251, u"Gain", u"%", u"25 %"}};
	script->setReply.display = u"75 % 한";
	script->body = u" Gain 0.75 🎵";
	VstEditCore core(factory(script), [] { return int64_t{0}; });
	const std::string json = core.selfTest(L"/private/test.dll");
	const auto parsed = subroute::parseJson(json);
	require(parsed.succeeded(), "Self-test did not return valid JSON");
	const auto& result = *parsed.value;
	require(result.at("opened").asBoolean() && result.at("name").asString() == "시험 VST",
		"Self-test did not record Open");
	require(result.at("parameters").asNumber() == 3 && result.at("writable").asNumber() == 1,
		"Self-test parameter counts are wrong");
	require(result.at("setId").asNumber() == 12 && result.at("setValue").asNumber() == 0.75
		&& result.at("setDisplay").asString() == "75 % 한", "Self-test did not set the right parameter");
	require(result.at("readChars").asNumber() == script->body.size(), "Self-test did not read the body");
	require(result.find("error") == nullptr, "Successful self-test reported an error");
	require(script->setIds == std::vector<uint32_t>{12} && script->setValues.size() == 1
		&& std::abs(script->setValues[0] - 0.75) < 1e-12, "Self-test did not choose the alternate value");
	require(script->closed == std::vector<unsigned>{1}, "Self-test did not close its session");
}

#ifdef EAPO_VST_WINE_HOST
void selfTestReportsFirstFailure()
{
	auto script = std::make_shared<Script>();
	script->openFailure = ReplyStatus::Unsupported;
	VstEditCore core(factory(script), [] { return int64_t{0}; });
	const auto parsed = subroute::parseJson(core.selfTest(L"/private/test.dll"));
	require(parsed.succeeded(), "Failed self-test did not return valid JSON");
	const auto& result = *parsed.value;
	require(!result.at("opened").asBoolean(), "Failed Open was reported as opened");
	const auto& error = result.at("error");
	require(error.at("status").asNumber() == static_cast<uint32_t>(ReplyStatus::Unsupported)
		&& error.at("message").asString() == "open refused", "Self-test did not report the first failure");
	require(script->closed == std::vector<unsigned>{1}, "Failed Open did not close its client");
}
#endif
}

int main()
{
	unsigned failures = 0;
	auto run = [&](const char* name, const std::function<void()>& test) {
		try { test(); std::printf("PASS %s\n", name); }
		catch (const std::exception& error) { ++failures; std::printf("FAIL %s: %s\n", name, error.what()); }
		catch (...) { ++failures; std::printf("FAIL %s: unknown exception\n", name); }
	};
	run("open/list/set/read pass-through", openAndPassThrough);
	run("starting a session does not block changes or sweep", startingSessionDoesNotBlockChangesOrSweep);
	run("unknown handle and idempotent close", unknownHandleAndIdempotentClose);
#ifdef EAPO_VST_WINE_HOST
	run("HostEditError status pass-through", hostStatusPassesThrough);
#endif
	run("transport failure removal", transportFailureRemovesSession);
	run("LRU eviction", thirdOpenEvictsLeastRecentlyUsed);
	run("idle sweep", sweepUsesStrictIdleLimit);
	run("unsupported factory", nullFactoryIsUnsupported);
	run("self-test writable selection", selfTestSelectsWritableParameter);
#ifdef EAPO_VST_WINE_HOST
	run("self-test failure", selfTestReportsFirstFailure);
#endif
	std::printf("RESULT %u failures\n", failures);
	return failures == 0 ? 0 : 1;
}
