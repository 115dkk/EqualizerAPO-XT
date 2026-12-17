/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Tests for the part of the install diagnostics that reads the registry.

	Only that part. The report's other sections ask the running machine about file
	ACLs, the elevation of this process and where its own profile is, and a test
	that asserted on those would be asserting on the machine running it. What can
	be judged is the endpoint scan: given a registry, which devices does it say
	have Equalizer APO attached, and does it survive the shapes a real machine
	produces - a driver-locked FxProperties key, an endpoint with a foreign APO,
	a machine with no MMDevices tree at all.

	That scan is also the one piece that used to exist only in PowerShell, where
	nothing tested it and the property GUIDs were written out a second time.
*/

#include <fstream>
#include <iterator>
#include <string>
#include "platform/windows/GuidText.h"
#include "services/registry/RegistryPaths.h"
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "services/registry/DeviceAPOInfoKeys.h"
#include "services/diagnostics/InstallDiagnostics.h"
#include "services/registry/WindowsRegistry.h"
#include "../TestHarness.h"
#include "EngineOrchestrationTestSupport.h"

#include "Tests/FakeRegistry.h"

namespace
{
using test::FakeRegistry;

const std::wstring renderGuid = L"{11111111-2222-3333-4444-555555555555}";
const std::wstring captureGuid = L"{22222222-3333-4444-5555-666666666666}";
const std::wstring foreignGuid = L"{33333333-4444-5555-6666-777777777777}";

bool anyLineContains(const std::vector<std::wstring>& lines, const std::wstring& needle)
{
	for (const std::wstring& line : lines)
	{
		if (line.find(needle) != std::wstring::npos)
			return true;
	}
	return false;
}

void seedEndpoint(FakeRegistry& registry, const wchar_t* root, const std::wstring& deviceGuid,
	const std::wstring& deviceName, const std::wstring& connectionName)
{
	const std::wstring deviceKey = std::wstring(root) + L"\\" + deviceGuid;
	registry.seedDword(deviceKey, L"DeviceState", 1);
	registry.seedString(deviceKey + L"\\Properties", deviceValueName, deviceName);
	registry.seedString(deviceKey + L"\\Properties", connectionValueName, connectionName);
}

TEST_CASE(EngineOrchestrationTests, testTheInstallReportKeepsItsUtf8BomAndWindowsLineEndings)
{
	const auto path = testFilePath(L"diagnose-utf8.txt");
	const std::vector<std::wstring> lines{L"Device: \uAC00", L"", L"A\nB"};
	harness.require(InstallDiagnostics::writeReportFile(path, lines) == path, "the complete report returns its path");
	std::ifstream file(path, std::ios::binary);
	const std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
	harness.expect(bytes == "\xEF\xBB\xBF" "Device: \xEA\xB0\x80\r\n\r\nA\r\nB\r\n", "the report has a BOM and CRLF for every newline");
}

TEST_CASE(EngineOrchestrationTests, testAnIncompleteInstallReportDoesNotAdvertiseItsPath)
{
	const auto path = testFilePath(L"diagnose-incomplete.txt");
	harness.expect(InstallDiagnostics::writeReportFile(testDirectory(), {L"report"}).empty(), "a directory is not a writable report file");
	const std::wstring invalid(1, static_cast<wchar_t>(0xD800));
	harness.expect(InstallDiagnostics::writeReportFile(path, {L"heading", invalid}).empty(), "an encoding failure after opening the file returns no report path");
	harness.expect(GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES, "the failure occurs after creating the file");
}

TEST_CASE(EngineOrchestrationTests, testTheScanNamesEveryEndpointHoldingOurApos)
{
	FakeRegistry registry;
	const std::wstring preMix = winutil::guidToString(EQUALIZERAPO_PRE_MIX_GUID);
	const std::wstring postMix = winutil::guidToString(EQUALIZERAPO_POST_MIX_GUID);

	seedEndpoint(registry, renderKeyPath, renderGuid, L"Test Speakers", L"Speakers");
	registry.seedString(renderKeyPath L"\\" + renderGuid + L"\\FxProperties", sfxGuidValueName, preMix);
	registry.seedString(renderKeyPath L"\\" + renderGuid + L"\\FxProperties", mfxGuidValueName, postMix);

	seedEndpoint(registry, captureKeyPath, captureGuid, L"Test Microphone", L"Internal Mic");
	registry.seedString(captureKeyPath L"\\" + captureGuid + L"\\FxProperties", sfxGuidValueName, preMix);

	const std::vector<std::wstring> lines = InstallDiagnostics::attachedEndpoints(registry);

	harness.requireEqual(lines.size(), size_t(2),
		"one line per endpoint that holds one of our CLSIDs, and none for anything else");
	harness.expect(anyLineContains(lines, L"Speakers Test Speakers"),
		"the render endpoint is named the way the user knows it, from the endpoint's own Properties values");
	harness.expect(anyLineContains(lines, L"SFX=pre-mix, MFX=post-mix"),
		"both slots are reported, and which of our two APOs is in each; a device with only one attached is a different problem from one with both");
	harness.expect(anyLineContains(lines, L"capture:"),
		"capture endpoints are scanned too, and marked, because an input device with our APO attached looks identical otherwise");
}

TEST_CASE(EngineOrchestrationTests, testTheScanIgnoresEndpointsWithSomebodyElsesApos)
{
	FakeRegistry registry;
	seedEndpoint(registry, renderKeyPath, renderGuid, L"Vendor Speakers", L"Speakers");
	registry.seedString(renderKeyPath L"\\" + renderGuid + L"\\FxProperties", sfxGuidValueName, foreignGuid);

	const std::vector<std::wstring> lines = InstallDiagnostics::attachedEndpoints(registry);

	harness.requireEqual(lines.size(), size_t(1),
		"a machine with no Equalizer APO attached produces exactly one line, which says so");
	harness.expect(anyLineContains(lines, L"no endpoint"),
		"and that line says it plainly rather than leaving the section empty, which would read as a failed scan");
}

TEST_CASE(EngineOrchestrationTests, testTheScanKeepsGoingPastAnEndpointItCannotRead)
{
	FakeRegistry registry;
	const std::wstring preMix = winutil::guidToString(EQUALIZERAPO_PRE_MIX_GUID);

	// A driver that locks its own FxProperties key is exactly the machine this
	// report gets run on, so the scan must not stop at it.
	seedEndpoint(registry, renderKeyPath, foreignGuid, L"Locked Device", L"Headphones");
	registry.seedString(renderKeyPath L"\\" + foreignGuid + L"\\FxProperties", sfxGuidValueName, preMix);
	registry.denyRead(renderKeyPath L"\\" + foreignGuid + L"\\FxProperties");

	seedEndpoint(registry, renderKeyPath, renderGuid, L"Working Device", L"Speakers");
	registry.seedString(renderKeyPath L"\\" + renderGuid + L"\\FxProperties", sfxGuidValueName, preMix);

	const std::vector<std::wstring> lines = InstallDiagnostics::attachedEndpoints(registry);

	harness.expect(anyLineContains(lines, L"could not be read"),
		"the endpoint that refused the read is reported as such, not silently dropped");
	harness.expect(anyLineContains(lines, L"Working Device"),
		"and the scan continues to the endpoints after it, which is the whole reason it catches per device");
}

TEST_CASE(EngineOrchestrationTests, testTheScanSurvivesAMachineWithNoAudioTree)
{
	FakeRegistry registry;

	const std::vector<std::wstring> lines = InstallDiagnostics::attachedEndpoints(registry);

	harness.requireEqual(lines.size(), size_t(1),
		"an empty registry is not an error for a read-only report");
	harness.expect(anyLineContains(lines, L"no endpoint"),
		"a missing MMDevices tree reads the same way as one with nothing attached, which is what it means");
}
} // namespace
