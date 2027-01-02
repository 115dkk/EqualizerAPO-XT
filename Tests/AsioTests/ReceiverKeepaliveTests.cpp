/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "EqualizerAPOHost/Keepalive.h"
#include "EqualizerAPOHost/KeepaliveFill.h"
#include "services/registry/DeviceAPOInfoKeys.h"
#include "devices/ReceiverEndpoints.h"
#include "Tests/FakeRegistry.h"
#include "../TestHarness.h"

#include <ks.h>
#include <ksmedia.h>

namespace
{
	test::HarnessAccess harness;

	TEST_CASE(ReceiverKeepaliveTests, testReceivingEndpoints)
	{
		test::FakeRegistry registry;
		harness.expect(receivingEndpoints(registry).empty(), "missing Child APOs is empty");
		const std::wstring first = L"{a6974eef-cbb1-4e81-b9ca-34b91fff5279}";
		const std::wstring second = L"{466A3ACF-0324-46F9-9A38-FB08FFDD208E}";
		const std::wstring child = std::wstring(childApoPath) + L"\\" + first;
		registry.seedKey(child);
		registry.seedKey(std::wstring(renderKeyPath) + L"\\" + first);
		harness.expect(receivingEndpoints(registry).empty(), "missing option is off");
		for (const wchar_t* value : {L"true", L"TRUE", L"1", L"", L"FALSE"})
		{
			registry.seedString(child, receiveFromEndpointsValueName, value);
			const auto found = receivingEndpoints(registry);
			harness.requireEqual(found.size(), size_t(1), "anything except lowercase false enables receiving");
			harness.expect(found.front() == first, "the endpoint subkey spelling is preserved");
		}
		registry.seedString(child, receiveFromEndpointsValueName, L"false");
		harness.expect(receivingEndpoints(registry).empty(), "lowercase false disables receiving");
		registry.seedString(std::wstring(childApoPath) + L"\\" + second, receiveFromEndpointsValueName, L"true");
		registry.seedKey(std::wstring(captureKeyPath) + L"\\" + second);
		harness.expect(receivingEndpoints(registry).empty(), "capture-only endpoint is excluded");
		registry.seedKey(std::wstring(renderKeyPath) + L"\\" + second);
		registry.seedDword(child, receiveFromEndpointsValueName, 1);
		const auto found = receivingEndpoints(registry);
		harness.requireEqual(found.size(), size_t(1), "a wrong-type record is skipped without losing a valid receiver");
		harness.expect(found.front() == second, "the other receiver survives the read failure");
		registry.denyRead(child);
		harness.expectEqual(receivingEndpoints(registry).size(), size_t(1), "an inaccessible subkey is skipped");
		registry.denyRead(childApoPath);
		harness.expect(receivingEndpoints(registry).empty(), "an inaccessible root does not throw");
	}

	TEST_CASE(ReceiverKeepaliveTests, testTailEndpoints)
	{
		test::FakeRegistry registry;
		const wchar_t* const preMix = L"{EACD2258-FCAC-4FF4-B36D-419E924A6D79}";
		const wchar_t* const postMix = L"{EC1CC9CE-FAED-4822-828A-82A81A6F018F}";
		const auto seed = [&](const std::wstring& name, const wchar_t* allowValue, const wchar_t* slot,
			const wchar_t* slotValue, bool render = true) {
			const std::wstring child = std::wstring(childApoPath) + L"\\" + name;
			registry.seedKey(child);
			if (allowValue != nullptr)
				registry.seedString(child, allowSilentBufferValueName, allowValue);
			if (!render)
				return;
			const std::wstring endpoint = std::wstring(renderKeyPath) + L"\\" + name;
			registry.seedKey(endpoint);
			const std::wstring fx = endpoint + L"\\FxProperties";
			registry.seedKey(fx);
			if (slot != nullptr)
				registry.seedString(fx, slot, slotValue);
		};

		seed(L"{tail-efx}", L"true", efxGuidValueName, postMix);
		seed(L"{tail-gfx}", L"true", gfxGuidValueName, preMix);
		seed(L"{tail-mfx}", L"true", mfxGuidValueName, postMix);
		seed(L"{tail-no-option}", nullptr, efxGuidValueName, postMix);
		seed(L"{tail-false}", L"false", efxGuidValueName, postMix);
		seed(L"{tail-upper-true}", L"TRUE", efxGuidValueName, postMix);
		seed(L"{tail-other-text}", L"1", efxGuidValueName, postMix);
		seed(L"{tail-sfx-only}", L"true", sfxGuidValueName, postMix);
		seed(L"{tail-lfx-only}", L"true", lfxGuidValueName, preMix);
		seed(L"{tail-no-render}", L"true", efxGuidValueName, postMix, false);
		seed(L"{tail-foreign}", L"true", efxGuidValueName, L"{00000000-0000-0000-0000-000000000001}");
		seed(L"{tail-not-guid}", L"true", efxGuidValueName, L"EqualizerAPO");
		seed(L"{tail-receiver}", L"true", efxGuidValueName, postMix);
		registry.seedString(std::wstring(childApoPath) + L"\\{tail-receiver}", receiveFromEndpointsValueName, L"true");

		const std::wstring mixed = L"{tail-unreadable-slot}";
		const std::wstring mixedChild = std::wstring(childApoPath) + L"\\" + mixed;
		const std::wstring mixedFx = std::wstring(renderKeyPath) + L"\\" + mixed + L"\\FxProperties";
		registry.seedString(mixedChild, allowSilentBufferValueName, L"true");
		registry.seedKey(mixedFx);
		registry.seedDword(mixedFx, gfxGuidValueName, 1);
		registry.seedString(mixedFx, efxGuidValueName, postMix);

		const std::vector<std::wstring> found = tailEndpoints(registry);
		const auto contains = [&found](const std::wstring& name) {
			return std::find(found.begin(), found.end(), name) != found.end();
		};
		harness.expectEqual(found.size(), size_t(4), "only exact true post-mix non-receivers are tail endpoints");
		harness.expect(contains(L"{tail-efx}"), "the post-mix APO in EFX counts");
		harness.expect(contains(L"{tail-gfx}"), "the APO in legacy GFX counts");
		harness.expect(contains(L"{tail-mfx}"), "the post-mix APO in MFX counts");
		harness.expect(contains(mixed), "an unreadable slot does not hide another matching post-mix slot");
		harness.expectFalse(contains(L"{tail-no-option}"), "a missing allow-silent value is excluded");
		harness.expectFalse(contains(L"{tail-false}"), "lowercase false is excluded");
		harness.expectFalse(contains(L"{tail-upper-true}"), "only lowercase true enables tail keepalive");
		harness.expectFalse(contains(L"{tail-other-text}"), "other allow-silent text is excluded");
		harness.expectFalse(contains(L"{tail-sfx-only}"), "SFX alone is not a post-mix installation");
		harness.expectFalse(contains(L"{tail-lfx-only}"), "LFX alone is not a post-mix installation");
		harness.expectFalse(contains(L"{tail-no-render}"), "a child record without a Render endpoint is excluded");
		harness.expectFalse(contains(L"{tail-foreign}"), "a foreign CLSID is excluded");
		harness.expectFalse(contains(L"{tail-not-guid}"), "a non-GUID slot value is excluded");
		harness.expectFalse(contains(L"{tail-receiver}"), "a Send receiver does not get a second tail worker");
	}

	TEST_CASE(ReceiverKeepaliveTests, testKeepaliveWorkersCountAsHostActivity)
	{
		test::FakeRegistry registry;
		const std::wstring guid = L"{a6974eef-cbb1-4e81-b9ca-34b91fff5279}";
		// FakeRegistry has no synchronization: seed before starting the reader,
		// and exercise removal by stopping the supervisor rather than writing.
		registry.seedString(std::wstring(childApoPath) + L"\\" + guid, receiveFromEndpointsValueName, L"true");
		registry.seedKey(std::wstring(renderKeyPath) + L"\\" + guid);
		eapo::asio::HostActivity activity;
		std::jthread supervisor = startKeepalive(activity, registry);
		const ULONGLONG deadline = GetTickCount64() + 3000;
		while (activity.activeStreams() != 1 && GetTickCount64() < deadline)
			Sleep(20);
		harness.expectEqual(activity.activeStreams(), 1, "a receiving endpoint keeps the host active even while opening fails");
		supervisor.request_stop();
		if (supervisor.joinable())
			supervisor.join();
		harness.expectEqual(activity.activeStreams(), 0, "stopping the supervisor joins workers and balances host activity");

		test::FakeRegistry tailRegistry;
		const std::wstring tailGuid = L"{tail-keepalive-test}";
		const std::wstring tailChild = std::wstring(childApoPath) + L"\\" + tailGuid;
		const std::wstring tailFx = std::wstring(renderKeyPath) + L"\\" + tailGuid + L"\\FxProperties";
		tailRegistry.seedString(tailChild, allowSilentBufferValueName, L"true");
		tailRegistry.seedString(tailFx, efxGuidValueName, L"{EC1CC9CE-FAED-4822-828A-82A81A6F018F}");
		std::jthread tailSupervisor = startKeepalive(activity, tailRegistry);
		const ULONGLONG tailDeadline = GetTickCount64() + 3000;
		while (activity.activeStreams() != 1 && GetTickCount64() < tailDeadline)
			Sleep(20);
		harness.expectEqual(activity.activeStreams(), 1,
			"a tail endpoint keeps the host active while its deliberately nonexistent device cannot open");
		tailSupervisor.request_stop();
		if (tailSupervisor.joinable())
			tailSupervisor.join();
		harness.expectEqual(activity.activeStreams(), 0, "stopping a tail worker balances host activity");

		test::FakeRegistry emptyRegistry;
		std::jthread emptySupervisor = startKeepalive(activity, emptyRegistry);
		bool stayedIdle = true;
		const ULONGLONG idleDeadline = GetTickCount64() + 1000;
		while (GetTickCount64() < idleDeadline)
		{
			stayedIdle = stayedIdle && activity.activeStreams() == 0;
			Sleep(20);
		}
		emptySupervisor.request_stop();
		if (emptySupervisor.joinable())
			emptySupervisor.join();
		harness.expect(stayedIdle, "an empty registry creates no active keepalive workers");
		harness.expectEqual(activity.activeStreams(), 0, "the empty supervisor leaves activity balanced");
	}

	WAVEFORMATEXTENSIBLE makeFormat(unsigned bits, bool floating, bool extensible, unsigned validBits = 0)
	{
		WAVEFORMATEXTENSIBLE format = {};
		format.Format.wFormatTag = extensible ? WAVE_FORMAT_EXTENSIBLE : (floating ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM);
		format.Format.nChannels = 3;
		format.Format.nSamplesPerSec = 48000;
		format.Format.wBitsPerSample = static_cast<WORD>(bits);
		format.Format.nBlockAlign = static_cast<WORD>(format.Format.nChannels * bits / 8);
		format.Format.nAvgBytesPerSec = format.Format.nSamplesPerSec * format.Format.nBlockAlign;
		format.Format.cbSize = extensible ? sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX) : 0;
		format.Samples.wValidBitsPerSample = static_cast<WORD>(validBits == 0 ? bits : validBits);
		format.SubFormat = floating ? KSDATAFORMAT_SUBTYPE_IEEE_FLOAT : KSDATAFORMAT_SUBTYPE_PCM;
		return format;
	}

	void checkFill(const WAVEFORMATEXTENSIBLE& format, bool floating, bool dither)
	{
		constexpr UINT32 frames = 4096;
		constexpr size_t guard = 19;
		constexpr BYTE sentinel = 0xa5;
		const size_t bytes = static_cast<size_t>(frames) * format.Format.nBlockAlign;
		std::vector<BYTE> storage(bytes + 2 * guard, sentinel);
		uint32_t rng = 0;
		harness.require(keepaliveFormatSupported(format.Format), "test format is supported");
		fillKeepalive(&storage[guard], frames, format.Format, dither, rng);
		harness.expect(std::all_of(storage.begin(), storage.begin() + guard, [](BYTE value) { return value == sentinel; })
			&& std::all_of(storage.end() - guard, storage.end(), [](BYTE value) { return value == sentinel; }),
			"fill leaves both guard regions untouched, including an unaligned destination");
		if (!dither)
		{
			harness.expect(std::all_of(storage.begin() + guard, storage.end() - guard, [](BYTE value) { return value == 0; }),
				"zero mode writes every byte as zero");
			harness.expectEqual(rng, uint32_t(0), "zero mode does not advance the generator");
			return;
		}

		bool bounded = true;
		bool positive = false;
		bool negative = false;
		bool aligned = true;
		const unsigned sampleBytes = format.Format.wBitsPerSample / 8;
		const unsigned validBits = format.Samples.wValidBitsPerSample;
		const unsigned shift = format.Format.wBitsPerSample - validBits;
		const double scale = std::ldexp(1.0, static_cast<int>(validBits) - 1);
		for (size_t i = 0; i < static_cast<size_t>(frames) * format.Format.nChannels; i++)
		{
			double value;
			if (floating)
			{
				float decoded;
				std::memcpy(&decoded, &storage[guard + i * sampleBytes], sizeof(decoded));
				value = decoded;
				bounded = bounded && std::isfinite(value) && std::abs(value) <= 2e-5;
			}
			else
			{
				uint32_t raw = 0;
				for (unsigned b = 0; b < sampleBytes; b++)
					raw |= static_cast<uint32_t>(storage[guard + i * sampleBytes + b]) << (b * 8);
				const unsigned bits = format.Format.wBitsPerSample;
				const int64_t decoded = (raw & (uint32_t(1) << (bits - 1))) != 0
					? static_cast<int64_t>(raw) - (int64_t(1) << bits) : raw;
				const double sample = static_cast<double>(decoded) / std::ldexp(1.0, static_cast<int>(shift));
				value = sample / scale;
				bounded = bounded && std::abs(sample) <= (validBits == 16 ? 1.0 : std::ceil(1e-5 * scale));
				aligned = aligned && (raw & ((uint32_t(1) << shift) - 1)) == 0;
			}
			positive = positive || value > 0;
			negative = negative || value < 0;
		}
		harness.expect(bounded, "dither stays within the float or PCM quantization bound");
		harness.expect(positive && negative, "dither contains both signs and is not all zero, including PCM16");
		harness.expect(aligned, "unused extensible PCM low bits remain zero");
	}

	TEST_CASE(ReceiverKeepaliveTests, testKeepaliveZeroFill)
	{
		for (bool extensible : {false, true})
		{
			checkFill(makeFormat(32, true, extensible), true, false);
			for (unsigned bits : {16u, 24u, 32u})
				checkFill(makeFormat(bits, false, extensible), false, false);
		}
	}

	TEST_CASE(ReceiverKeepaliveTests, testKeepaliveDitherFill)
	{
		for (bool extensible : {false, true})
		{
			checkFill(makeFormat(32, true, extensible), true, true);
			for (unsigned bits : {16u, 24u, 32u})
				checkFill(makeFormat(bits, false, extensible), false, true);
		}
		checkFill(makeFormat(32, false, true, 24), false, true);
		checkFill(makeFormat(24, false, true, 20), false, true);
	}

	TEST_CASE(ReceiverKeepaliveTests, testKeepaliveEmptyAndUnsupportedFill)
	{
		WAVEFORMATEXTENSIBLE format = makeFormat(32, true, true);
		BYTE guard = 0xa5;
		uint32_t rng = 0;
		fillKeepalive(&guard, 0, format.Format, true, rng);
		harness.expect(guard == 0xa5 && rng == 0, "zero frames change neither storage nor generator");
		format.Format.cbSize = 0;
		harness.expectFalse(keepaliveFormatSupported(format.Format), "truncated extensible format is refused");
		std::vector<BYTE> data(format.Format.nBlockAlign + 1, 0xa5);
		fillKeepalive(data.data(), 1, format.Format, true, rng);
		harness.expect(std::all_of(data.begin(), data.end() - 1, [](BYTE value) { return value == 0; })
			&& data.back() == 0xa5, "unsupported format is zeroed without overrunning");
		format = makeFormat(32, true, false);
		format.Format.nBlockAlign--;
		harness.expectFalse(keepaliveFormatSupported(format.Format), "bad block alignment is refused");
	}
}
