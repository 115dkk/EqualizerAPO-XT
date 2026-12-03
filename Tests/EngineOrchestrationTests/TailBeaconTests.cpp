/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <array>
#include <cstdint>
#include <string>

#include "runtime/ipc/TailBeacon.h"
#include "../TestHarness.h"

namespace
{
namespace tail = eapo::ipc::tail;

std::wstring mappingPrefix()
{
	return L"Local\\EAPO.TailBeacon.Tests." + std::to_wstring(GetCurrentProcessId()) + L".";
}

std::wstring mappingName(const wchar_t* suffix)
{
	return mappingPrefix() + suffix;
}

TEST_CASE(EngineOrchestrationTests, testTailBeaconMappingName)
{
	const std::wstring prefix = mappingPrefix() + L"PrefixCase.";
	constexpr wchar_t guid[] = L"{0B672D6D-CAEF-45CF-AF4F-EA11E2A4B4F2}";
	wchar_t name[tail::kMappingNameCapacity];
	harness.require(tail::mappingNameFor(name, prefix.c_str(), guid), "tail beacon mapping name fits");
	harness.expectTrue(name == prefix + L"{0b672d6d-caef-45cf-af4f-ea11e2a4b4f2}",
		"only the endpoint GUID is folded to lower case");
	harness.expectTrue(!tail::mappingNameFor(name, prefix.c_str(), L"") && name[0] == L'\0',
		"an empty endpoint GUID is rejected and clears the output");
	harness.expectTrue(!tail::mappingNameFor(name, prefix.c_str(), nullptr) && name[0] == L'\0',
		"a null endpoint GUID is rejected and clears the output");
	const std::wstring tooLongGuid = L"{" + std::wstring(tail::kMappingNameCapacity, L'A') + L"}";
	harness.expectTrue(!tail::mappingNameFor(name, prefix.c_str(), tooLongGuid.c_str()) && name[0] == L'\0',
		"an endpoint GUID that does not fit is rejected");
}

TEST_CASE(EngineOrchestrationTests, testTailBeaconPublicationAndUpdates)
{
	const std::wstring name = mappingName(L"publication");
	const std::uint32_t before = tail::nowMs();
	tail::Publication publication(name.c_str());
	const std::uint32_t after = tail::nowMs();
	harness.require(publication.published(), "a fresh local tail beacon publishes");
	tail::Reader reader(name.c_str());
	const auto created = reader.read();
	harness.require(created.has_value(), "a reader opens the published tail beacon");
	harness.expectEqual(created->lastBlockMs, created->lastAudibleMs,
		"a fresh publication initializes both times equally");
	harness.expectTrue(static_cast<std::uint32_t>(created->lastBlockMs - before)
		<= static_cast<std::uint32_t>(after - before),
		"the initial times fall between the surrounding clock reads");

	const std::uint32_t initialAudible = created->lastAudibleMs;
	constexpr std::uint32_t silentTime = 1001;
	publication.noteBlock(silentTime, false);
	const auto silent = reader.read();
	harness.require(silent.has_value(), "the reader remains attached after a silent update");
	harness.expectEqual(silent->lastBlockMs, silentTime, "a silent block advances the block time");
	harness.expectEqual(silent->lastAudibleMs, initialAudible,
		"a silent block leaves the audible time unchanged");

	constexpr std::uint32_t audibleTime = 1002;
	publication.noteBlock(audibleTime, true);
	const auto audible = reader.read();
	harness.require(audible.has_value(), "the reader sees an audible update");
	harness.expectEqual(audible->lastBlockMs, audibleTime, "an audible block advances the block time");
	harness.expectEqual(audible->lastAudibleMs, audibleTime, "an audible block advances the audible time");

	tail::Publication second(name.c_str());
	harness.require(second.published(), "a second publisher opens the shared section");
	constexpr std::uint32_t secondTime = 1003;
	second.noteBlock(secondTime, true);
	const auto shared = reader.read();
	harness.require(shared.has_value(), "the original reader remains attached to the shared section");
	harness.expectEqual(shared->lastBlockMs, secondTime, "the reader sees the second publisher's block time");
	harness.expectEqual(shared->lastAudibleMs, secondTime, "the reader sees the second publisher's audible time");
}

TEST_CASE(EngineOrchestrationTests, testTailBeaconMissingPublication)
{
	const std::wstring name = mappingName(L"missing");
	tail::Reader reader(name.c_str());
	harness.expectTrue(!reader.read(), "a reader returns nothing when nobody created the section");
}

TEST_CASE(EngineOrchestrationTests, testTailBeaconDecode)
{
	tail::Region region{0x54504145, 1, 23, 17};
	harness.expectTrue(!tail::decode(nullptr, sizeof(region)), "decode rejects null data");
	harness.expectTrue(!tail::decode(&region, sizeof(region) - 1), "decode rejects a short region");

	region.magic = 0;
	harness.expectTrue(!tail::decode(&region, sizeof(region)), "decode rejects the wrong magic");
	region.magic = 0x54504145;
	region.layout = 2;
	harness.expectTrue(!tail::decode(&region, sizeof(region)), "decode rejects the wrong layout");
	region.layout = 1;
	const auto decoded = tail::decode(&region, sizeof(region));
	harness.require(decoded.has_value(), "decode accepts a layout-one tail beacon region");
	harness.expectEqual(decoded->lastBlockMs, std::uint32_t(23), "decode returns the block time");
	harness.expectEqual(decoded->lastAudibleMs, std::uint32_t(17), "decode returns the audible time");
}

TEST_CASE(EngineOrchestrationTests, testTailBeaconAudibleThreshold)
{
	std::array<float, 4> floats{};
	harness.expectTrue(!tail::audible(floats.data(), floats.size()), "all-zero float samples are quiet");
	floats.fill(1e-7f);
	harness.expectTrue(!tail::audible(floats.data(), floats.size()), "float samples at 1e-7 are quiet");
	floats[2] = 2e-6f;
	harness.expectTrue(tail::audible(floats.data(), floats.size()), "one positive float sample at 2e-6 is audible");
	floats[2] = -2e-6f;
	harness.expectTrue(tail::audible(floats.data(), floats.size()), "one negative float sample at 2e-6 is audible");
	harness.expectTrue(!tail::audible(static_cast<const float*>(nullptr), 0), "zero float samples are quiet");

	std::array<double, 4> doubles{};
	harness.expectTrue(!tail::audible(doubles.data(), doubles.size()), "all-zero double samples are quiet");
	doubles.fill(1e-7);
	harness.expectTrue(!tail::audible(doubles.data(), doubles.size()), "double samples at 1e-7 are quiet");
	doubles[2] = 2e-6;
	harness.expectTrue(tail::audible(doubles.data(), doubles.size()), "one positive double sample at 2e-6 is audible");
	doubles[2] = -2e-6;
	harness.expectTrue(tail::audible(doubles.data(), doubles.size()), "one negative double sample at 2e-6 is audible");
	harness.expectTrue(!tail::audible(static_cast<const double*>(nullptr), 0), "zero double samples are quiet");
}
}
