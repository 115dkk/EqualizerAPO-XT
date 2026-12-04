/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Unit tests for DeviceAPOInfo::load, install and uninstall, driven through
	the IRegistry port with an in-memory fake. Until the port existed these
	three functions had no unit test at all: every one of them writes to
	HKLM\...\MMDevices\Audio, so running them under test would have rewritten
	the APO chain of a real audio endpoint on the machine doing the testing.

	What these tests are for: they record what the code does today. Most of them
	were written before install() ran inside a RegistryTransaction, so that the
	rework could be judged against them; the last two were added with it and are
	the ones that stage a failure midway and check what is left behind. They are
	not a specification. Where the current behaviour looks questionable it is left
	alone and reported, not asserted - a test that pins a wart makes the wart
	harder to remove.

	load()'s install-mode inference used to ask the running Windows whether it
	was 8.1 or newer, so these tests expected whichever answer the host
	justified. The minimum supported Windows is now 10 1809 (Qt 6.10) and the
	question is gone (audit #348 TD-53); the inference depends on the registry
	alone.
*/

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include "platform/windows/GuidText.h"
#include "platform/windows/ComPtr.h"
#include "services/registry/RegistryPaths.h"
#include <string>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
// Unknwn.h before mmdeviceapi.h, matching services/audio/AudioFormatProbe.cpp: the
// MIDL header needs the COM base types, and WIN32_LEAN_AND_MEAN keeps
// windows.h from supplying them. mmdeviceapi.h is here only for the
// DEVICE_STATE_* bits load() tests, and mmreg.h for the WAVEFORMATEXTENSIBLE
// that goes into the endpoint's format value.
#include <Unknwn.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>

#include "asio/AsioRegistration.h"
#include "asio/WrapperRecord.h"
#include "devices/ApoRuntimeFacts.h"
#include "devices/DeviceAPOInfo.h"
#include "devices/DeviceChange.h"
#include "devices/DeviceEnumeration.h"
#include "devices/DeviceUninstallSweep.h"
#include "devices/VoicemeeterAPOInfo.h"
#include "services/registry/DeviceAPOInfoKeys.h"
#include "devices/VoicemeeterDetection.h"
#include "services/install/ApoRegistration.h"
#include "services/security/AudioEngineAccess.h"
#include "services/windows/WindowsService.h"
#include "services/registry/WindowsRegistry.h"
#include "../TestHarness.h"

#include "Tests/FakeRegistry.h"

#include "EngineOrchestrationTestSupport.h"

namespace
{
using test::FakeRegistry;

const std::wstring testDeviceGuid = L"{11111111-2222-3333-4444-555555555555}";
// A second, valid GUID handed to load() as the default-device argument. Any
// non-empty value keeps load() from asking the COM device enumerator which
// endpoint is default, which is the one thing in load() the port cannot stand
// in for.
const std::wstring otherDeviceGuid = L"{99999999-8888-7777-6666-555555555555}";
const std::wstring vendorPreMixGuid = L"{AAAAAAAA-1111-2222-3333-444444444444}";
const std::wstring vendorPostMixGuid = L"{BBBBBBBB-1111-2222-3333-444444444444}";

const std::wstring renderDeviceKey = renderKeyPath L"\\" + testDeviceGuid;
const std::wstring propertiesKey = renderDeviceKey + L"\\Properties";
const std::wstring fxPropertiesKey = renderDeviceKey + L"\\FxProperties";
const std::wstring childApoKey = childApoPath L"\\" + testDeviceGuid;

const std::wstring deviceName = L"Test Audio Device";
const std::wstring connectionName = L"Speakers";

// The harness formats diagnostics into a narrow ostringstream, which has no
// insertion operator for wide strings. Every value these tests compare is
// ASCII, so a byte-wise narrowing is enough to keep failures readable.
std::string narrow(const std::wstring& text)
{
	std::string result;
	result.reserve(text.size());
	for (wchar_t character : text)
		result.push_back(character < 128 ? static_cast<char>(character) : '?');
	return result;
}

// The registry shape Windows keeps for one render endpoint: the device key
// with its DeviceState, and the Properties subkey holding the two friendly
// names load() reads. FxProperties is left out on purpose - each test adds the
// FxProperties shape it is about.
void seedRenderDevice(FakeRegistry& registry, unsigned long deviceState = DEVICE_STATE_ACTIVE)
{
	registry.seedDword(renderDeviceKey, L"DeviceState", deviceState);
	registry.seedString(propertiesKey, connectionValueName, connectionName);
	registry.seedString(propertiesKey, deviceValueName, deviceName);
}

std::vector<unsigned char> endpointFormatBlob(WORD tag, WORD containerBits, WORD validBits,
	const GUID& subFormat, size_t waveBytes)
{
	WAVEFORMATEXTENSIBLE format = {};
	format.Format.wFormatTag = tag;
	format.Format.nChannels = 2;
	format.Format.nSamplesPerSec = 48000;
	format.Format.wBitsPerSample = containerBits;
	format.Format.cbSize = tag == WAVE_FORMAT_EXTENSIBLE
		? static_cast<WORD>(sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) : 0;
	format.Samples.wValidBitsPerSample = validBits;
	format.dwChannelMask = 3;
	format.SubFormat = subFormat;
	std::vector<unsigned char> blob(8 + waveBytes, 0);
	std::memcpy(blob.data() + 8, &format, waveBytes);
	return blob;
}

TEST_CASE(EngineOrchestrationTests, testEndpointFormatReportsOnlyIntegerPcmDepth)
{
	struct FormatCase
	{
		const char* name = nullptr;
		std::vector<unsigned char> blob;
		unsigned expectedBits = 0;
	};
	const std::vector<FormatCase> cases = {
		{"extensible PCM 24 in 24", endpointFormatBlob(WAVE_FORMAT_EXTENSIBLE, 24, 24, KSDATAFORMAT_SUBTYPE_PCM, sizeof(WAVEFORMATEXTENSIBLE)), 24},
		{"extensible PCM 24 in 32", endpointFormatBlob(WAVE_FORMAT_EXTENSIBLE, 32, 24, KSDATAFORMAT_SUBTYPE_PCM, sizeof(WAVEFORMATEXTENSIBLE)), 24},
		{"extensible PCM 16", endpointFormatBlob(WAVE_FORMAT_EXTENSIBLE, 16, 16, KSDATAFORMAT_SUBTYPE_PCM, sizeof(WAVEFORMATEXTENSIBLE)), 16},
		{"plain PCM 16", endpointFormatBlob(WAVE_FORMAT_PCM, 16, 0, GUID_NULL, sizeof(WAVEFORMATEX)), 16},
		{"extensible IEEE float 32", endpointFormatBlob(WAVE_FORMAT_EXTENSIBLE, 32, 32, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT, sizeof(WAVEFORMATEXTENSIBLE)), 0},
		{"plain IEEE float 32", endpointFormatBlob(WAVE_FORMAT_IEEE_FLOAT, 32, 0, GUID_NULL, sizeof(WAVEFORMATEX)), 0},
		{"truncated PCM", endpointFormatBlob(WAVE_FORMAT_PCM, 16, 0, GUID_NULL, sizeof(WAVEFORMATEX) - 1), 0}
	};
	for (const FormatCase& formatCase : cases)
	{
		FakeRegistry registry;
		seedRenderDevice(registry);
		registry.seedBinary(propertiesKey, formatValueName, formatCase.blob);
		DeviceAPOInfo info(registry);
		harness.require(info.load(testDeviceGuid, otherDeviceGuid), std::string(formatCase.name) + " loads");
		harness.expectEqual(info.getOutputPcmBits(), formatCase.expectedBits,
			std::string(formatCase.name) + " reports its integer PCM depth");
	}
}

std::wstring ourPreMixGuid()
{
	return winutil::guidToString(EQUALIZERAPO_PRE_MIX_GUID);
}

std::wstring ourPostMixGuid()
{
	return winutil::guidToString(EQUALIZERAPO_POST_MIX_GUID);
}

TEST_CASE(EngineOrchestrationTests, testLoadWithoutFxPropertiesReportsNoDriverEffectChain)
{
	FakeRegistry registry;
	seedRenderDevice(registry);

	// The endpoint's mix format, stored the way Windows stores it: eight bytes
	// of header the audio stack owns, then the WAVEFORMATEX(TENSIBLE) itself.
	// That offset is the surprising part of the parse, so pin it.
	std::vector<unsigned char> formatBlob(8 + sizeof(WAVEFORMATEXTENSIBLE), 0);
	WAVEFORMATEXTENSIBLE waveFormat = {};
	waveFormat.Format.wFormatTag = static_cast<WORD>(WAVE_FORMAT_EXTENSIBLE);
	waveFormat.Format.nChannels = static_cast<WORD>(6);
	waveFormat.Format.nSamplesPerSec = 48000ul;
	waveFormat.Format.wBitsPerSample = static_cast<WORD>(32);
	waveFormat.Format.cbSize = static_cast<WORD>(sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX));
	waveFormat.dwChannelMask = 0x3Ful; // 5.1
	std::memcpy(formatBlob.data() + 8, &waveFormat, sizeof(waveFormat));
	registry.seedBinary(propertiesKey, formatValueName, formatBlob);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid),
		"a present device has to load even with no FxProperties key, because that is exactly the device the user still needs to be offered");

	harness.expectFalse(info.isInstalled(),
		"nothing of ours can be registered when the key our GUIDs would live in does not exist");
	harness.expectFalse(info.hasDriverEffectChain(),
		"a missing FxProperties key means the driver published no effect chain, so installing has to create the key");
	harness.expectFalse(info.isInput(),
		"the device was seeded below Render, so load has to classify it as an output");
	harness.expectEqual(narrow(info.getDeviceName()), narrow(deviceName),
		"the device name comes from the Properties value the endpoint stores it in");
	harness.expectEqual(narrow(info.getConnectionName()), narrow(connectionName),
		"the connection name comes from its own Properties value, not from the device name");
	harness.expectEqual(info.getChannelCount(), 6u,
		"the channel count is read from the WAVEFORMATEX that starts eight bytes into the format blob");
	harness.expectEqual(info.getSampleRate(), 48000u,
		"the sample rate comes from the same WAVEFORMATEX");
	harness.expectEqual(info.getChannelMask(), 0x3Ful,
		"an extensible format carries the channel mask, so the separate mask value is not consulted");
	harness.expectEqual(static_cast<int>(info.getCurrentInstallState().installMode),
		static_cast<int>(DeviceAPOInfo::INSTALL_LFX_GFX),
		"a device with no FxProperties key keeps LFX/GFX: the audio engine feeds a mode-unaware driver through the legacy slots only (the capture gate measured an SFX registration on such a device as never loaded)");
}

TEST_CASE(EngineOrchestrationTests, testLoadSkipsDevicesTheDriverReportsAsNotPresent)
{
	FakeRegistry registry;
	seedRenderDevice(registry, DEVICE_STATE_NOTPRESENT);

	DeviceAPOInfo info(registry);
	harness.expectFalse(info.load(testDeviceGuid, otherDeviceGuid),
		"a not-present endpoint is rejected by load, which is how loadAllInfos keeps unplugged-and-forgotten hardware out of the device list");
}

TEST_CASE(EngineOrchestrationTests, testLoadTreatsTheUndocumentedDisabledFlagAsDisabled)
{
	FakeRegistry registry;
	// Disabled endpoints do not carry DEVICE_STATE_DISABLED in the registry;
	// they carry 0x10000000, which is why load tests both bits.
	seedRenderDevice(registry, 0x10000000);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid),
		"a disabled device still loads, it is only marked");
	harness.expect(info.isDisabled(),
		"0x10000000 is the value Windows actually writes for a disabled endpoint, so recognising only DEVICE_STATE_DISABLED would report it as enabled");
	harness.expectFalse(info.isUnplugged(),
		"the disabled bit must not be mistaken for the unplugged one");
}

TEST_CASE(EngineOrchestrationTests, testLoadWithForeignApoGuidsReportsNotInstalled)
{
	FakeRegistry registry;
	seedRenderDevice(registry);
	registry.seedString(fxPropertiesKey, sfxGuidValueName, vendorPreMixGuid);
	registry.seedString(fxPropertiesKey, mfxGuidValueName, vendorPostMixGuid);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid),
		"a device carrying someone else's APOs loads like any other");

	harness.expectFalse(info.isInstalled(),
		"the driver's own APO GUIDs are not ours, so nothing is installed");
	harness.expect(info.hasDriverEffectChain(),
		"the FxProperties key exists, so installing will not have to create it");
	// getOriginalAPO* answers for the mode the GUI has selected rather than the
	// one load inferred, so select the mode these slots belong to before asking.
	info.getSelectedInstallState().installMode = DeviceAPOInfo::INSTALL_SFX_MFX;
	harness.expect(info.getOriginalAPOPreMix() == vendorPreMixGuid,
		"the driver's SFX APO is what a chained install would have to keep running in front of ours, so it is reported as the original pre-mix APO");
	harness.expect(info.getOriginalAPOPostMix() == vendorPostMixGuid,
		"the MFX slot answers the same way for the post-mix half");

	harness.expectEqual(static_cast<int>(info.getCurrentInstallState().installMode),
		static_cast<int>(DeviceAPOInfo::INSTALL_SFX_EFX),
		"a driver that supplies SFX/MFX gets the SFX/EFX mode");
}

TEST_CASE(EngineOrchestrationTests, testLoadInfersLfxGfxWhenTheDriverSuppliesOnlyLegacySlots)
{
	FakeRegistry registry;
	seedRenderDevice(registry);
	registry.seedString(fxPropertiesKey, lfxGuidValueName, vendorPreMixGuid);
	registry.seedString(fxPropertiesKey, gfxGuidValueName, vendorPostMixGuid);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the device loads");

	harness.expectEqual(static_cast<int>(info.getCurrentInstallState().installMode),
		static_cast<int>(DeviceAPOInfo::INSTALL_LFX_GFX),
		"when the driver populated only the legacy LFX/GFX slots, installing into SFX/EFX would bypass its effects, so the legacy mode is kept");
}

TEST_CASE(EngineOrchestrationTests, testLoadInfersSfxMfxForACombinedBluetoothDevice)
{
	FakeRegistry registry;
	seedRenderDevice(registry);
	registry.seedString(fxPropertiesKey, sfxGuidValueName, vendorPreMixGuid);
	// Windows 11 combines the two halves of a Bluetooth headset into one
	// endpoint, and EFX does not run on the result.
	registry.seedString(propertiesKey, combinedDeviceValueName, L"1");

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the device loads");

	harness.expectEqual(static_cast<int>(info.getCurrentInstallState().installMode),
		static_cast<int>(DeviceAPOInfo::INSTALL_SFX_MFX),
		"a combined Bluetooth endpoint falls back to SFX/MFX because its EFX slot is never reached");
}

TEST_CASE(EngineOrchestrationTests, testLoadDetectsOurApoAndRecoversTheInstallState)
{
	FakeRegistry registry;
	seedRenderDevice(registry);
	registry.seedString(fxPropertiesKey, sfxGuidValueName, ourPreMixGuid());
	registry.seedString(fxPropertiesKey, mfxGuidValueName, ourPostMixGuid());
	registry.seedString(childApoKey, versionValueName, installVersion);
	for (const wchar_t* valueName : allGuidValueNames)
		registry.seedString(childApoKey, valueName, APOGUID_NOVALUE);
	registry.seedString(childApoKey, preMixChildGuidValueName, L"");
	registry.seedString(childApoKey, postMixChildGuidValueName, L"");
	registry.seedString(childApoKey, allowSilentBufferValueName, L"false");

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the device loads");

	harness.expect(info.isInstalled(),
		"finding our own pre-mix GUID in an FxProperties slot is what installed means");
	harness.expectFalse(info.canBeUpgraded(),
		"the recorded version matches the one this build installs, so there is nothing to upgrade");

	const DeviceAPOInfo::InstallState& state = info.getCurrentInstallState();
	harness.expectEqual(static_cast<int>(state.installMode), static_cast<int>(DeviceAPOInfo::INSTALL_SFX_MFX),
		"our GUIDs sit in the SFX and MFX slots, so the mode is inferred from where they were found rather than from a stored setting");
	harness.expect(state.installPreMix,
		"the SFX slot holds our pre-mix APO, so the pre-mix half is installed");
	harness.expect(state.installPostMix,
		"the MFX slot holds our post-mix APO, so the post-mix half is installed");
	harness.expectFalse(state.useOriginalAPOPreMix,
		"an empty PreMixChild means no original APO was chained behind ours");
	harness.expectFalse(state.allowSilentBufferModification,
		"AllowSilentBufferModification was written as false, and anything other than the literal false counts as true");
	harness.expect(state.autoAdjust,
		"automatic adjustment stays on unless a DisableAutomaticAdjustment value says otherwise");
}

// The install record the APO reads when audiodg initializes it: our GUIDs in
// SFX and MFX, and the driver's own APOs recorded behind them.
void seedInstalledWithChildApos(FakeRegistry& registry)
{
	seedRenderDevice(registry);
	registry.seedString(fxPropertiesKey, sfxGuidValueName, ourPreMixGuid());
	registry.seedString(fxPropertiesKey, mfxGuidValueName, ourPostMixGuid());
	registry.seedString(childApoKey, versionValueName, installVersion);
	for (const wchar_t* valueName : allGuidValueNames)
		registry.seedString(childApoKey, valueName, APOGUID_NOVALUE);
	registry.seedString(childApoKey, preMixChildGuidValueName, vendorPreMixGuid);
	registry.seedString(childApoKey, postMixChildGuidValueName, vendorPostMixGuid);
	registry.seedString(childApoKey, allowSilentBufferValueName, L"true");
	registry.seedString(childApoKey, resampleReceivedValueName, L"true");
}

// Audit #348 F11/TD-47: what EqualizerAPO::Initialize reads about its
// endpoint, through the port and without the default-endpoint lookup.
TEST_CASE(EngineOrchestrationTests, testApoRuntimeFactsComeFromTheInstallRecord)
{
	FakeRegistry registry;
	seedInstalledWithChildApos(registry);
	registry.seedBinary(propertiesKey, formatValueName,
		endpointFormatBlob(WAVE_FORMAT_EXTENSIBLE, 32, 24, KSDATAFORMAT_SUBTYPE_PCM, sizeof(WAVEFORMATEXTENSIBLE)));

	const std::optional<ApoRuntimeFacts> preMix = readApoRuntimeFacts(registry, testDeviceGuid, true);
	harness.require(preMix.has_value(), "a present endpoint has facts");
	harness.expectFalse(preMix->capture, "a render endpoint is not a capture one");
	harness.expect(preMix->postMixInstalled, "the MFX slot holds our post-mix APO");
	harness.expectEqual(narrow(preMix->deviceName), narrow(deviceName), "the device name");
	harness.expectEqual(narrow(preMix->connectionName), narrow(connectionName), "the connection name");
	harness.expectEqual(narrow(preMix->deviceGuid), narrow(testDeviceGuid), "the endpoint GUID");
	harness.expectEqual(preMix->outputPcmBits, 24u, "the endpoint PCM depth reaches the APO runtime facts");
	harness.expectEqual(narrow(preMix->childApoGuid), narrow(vendorPreMixGuid), "the pre-mix instance wraps the driver's pre-mix APO");
	harness.expect(preMix->allowSilentBufferModification, "AllowSilentBufferModification was written as true");
	harness.expect(preMix->resampleReceived, "ResampleReceived reaches the APO runtime facts");

	const std::optional<ApoRuntimeFacts> postMix = readApoRuntimeFacts(registry, testDeviceGuid, false);
	harness.require(postMix.has_value(), "the post-mix instance reads the same endpoint");
	harness.expectEqual(narrow(postMix->childApoGuid), narrow(vendorPostMixGuid), "the post-mix instance wraps the driver's post-mix APO");
}

TEST_CASE(EngineOrchestrationTests, testApoRuntimeFactsDropTheInstallSentinels)
{
	harness.expectFalse(isChildApoGuid(L""), "no child recorded");
	harness.expectFalse(isChildApoGuid(APOGUID_NULL), "the NULL sentinel is not an APO");
	harness.expectFalse(isChildApoGuid(APOGUID_NOKEY), "the NOKEY sentinel is not an APO");
	harness.expectFalse(isChildApoGuid(APOGUID_NOVALUE), "the NOVALUE sentinel is not an APO");
	harness.expect(isChildApoGuid(vendorPreMixGuid), "a CLSID is");

	FakeRegistry registry;
	seedInstalledWithChildApos(registry);
	registry.seedString(childApoKey, preMixChildGuidValueName, APOGUID_NOKEY);
	const std::optional<ApoRuntimeFacts> facts = readApoRuntimeFacts(registry, testDeviceGuid, true);
	harness.require(facts.has_value(), "the endpoint has facts");
	harness.expect(facts->childApoGuid.empty(), "a sentinel in the record means there is no child APO to create");
}

TEST_CASE(EngineOrchestrationTests, testApoRuntimeFactsSkipAnAbsentEndpoint)
{
	FakeRegistry registry;
	seedRenderDevice(registry, DEVICE_STATE_NOTPRESENT);
	harness.expectFalse(readApoRuntimeFacts(registry, testDeviceGuid, true).has_value(),
		"a not-present endpoint has no facts, and the APO keeps its defaults");
}

// A failing ASIO record read used to throw out of load() and take the child
// APO and the capture flag with it.
TEST_CASE(EngineOrchestrationTests, testApoRuntimeFactsSurviveAnUnreadableAsioRecord)
{
	FakeRegistry registry;
	seedInstalledWithChildApos(registry);
	const std::wstring recordKey = eapo::asio::WrapperRecords::recordKey(eapo::asio::AsioRegistration::wrapperClsidFor(testDeviceGuid));
	registry.seedString(recordKey, L"TargetKind", L"WasapiExclusive");
	registry.denyRead(recordKey);

	bool threw = false;
	std::optional<ApoRuntimeFacts> facts;
	try
	{
		facts = readApoRuntimeFacts(registry, testDeviceGuid, true);
	}
	catch (const RegistryError&)
	{
		threw = true;
	}
	harness.expectFalse(threw, "an unreadable ASIO entry does not throw the endpoint's facts away");
	harness.expect(facts.has_value() && facts->childApoGuid == vendorPreMixGuid, "the child APO is still found");
}

TEST_CASE(EngineOrchestrationTests, testLoadRejectsAnInstallationFromANewerBuild)
{
	FakeRegistry registry;
	seedRenderDevice(registry);
	registry.seedString(fxPropertiesKey, sfxGuidValueName, ourPreMixGuid());
	registry.seedString(childApoKey, versionValueName, L"3");

	DeviceAPOInfo info(registry);
	bool refused = false;
	try
	{
		info.load(testDeviceGuid, otherDeviceGuid);
	}
	catch (const DeviceException&)
	{
		refused = true;
	}

	harness.expect(refused,
		"a stored version this build does not know means a newer Equalizer APO owns the device; load refuses rather than rewriting an installation it cannot describe");
}

TEST_CASE(EngineOrchestrationTests, testLoadTreatsAVersionlessInstallationAsUpgradable)
{
	FakeRegistry registry;
	seedRenderDevice(registry);
	registry.seedString(fxPropertiesKey, lfxGuidValueName, ourPreMixGuid());
	registry.seedString(fxPropertiesKey, gfxGuidValueName, ourPostMixGuid());
	// Version 1 installations wrote no Version value at all; the mismatch is
	// what an upgrade is detected by.
	registry.seedString(childApoKey, lfxGuidValueName, vendorPreMixGuid);
	registry.seedString(childApoKey, gfxGuidValueName, APOGUID_NOVALUE);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the device loads");

	harness.expect(info.isInstalled(),
		"an old installation is still an installation");
	harness.expect(info.canBeUpgraded(),
		"a Child APOs key with no Version value is version 1, which differs from the version this build installs");
	harness.expect(info.getPreMixChildGuid() == vendorPreMixGuid,
		"the version 1 layout stored the chained pre-mix APO in the LFX slot of the Child APOs key, and that is where the upgrade path reads it from");
}

// Installs onto a device whose driver supplied no FxProperties key at all, and
// returns the state that was asked for so the caller can compare against it.
DeviceAPOInfo::InstallState installOnBareDevice(test::Harness& harness, FakeRegistry& registry)
{
	seedRenderDevice(registry);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the device loads before installing");

	DeviceAPOInfo::InstallState& selected = info.getSelectedInstallState();
	selected.installPreMix = true;
	selected.installPostMix = true;
	selected.useOriginalAPOPreMix = false;
	selected.useOriginalAPOPostMix = false;
	selected.installMode = DeviceAPOInfo::INSTALL_SFX_MFX;
	selected.allowSilentBufferModification = true;
	selected.autoAdjust = false;
	const DeviceAPOInfo::InstallState requested = selected;

	info.install();
	const DeviceInstallReport& report = info.getLastOperationReport();
	harness.expectFalse(report.fxPropertiesExisted,
		"the install report retains the absent driver chain even after creating FxProperties");
	const std::vector<std::wstring> lines = report.toLines();
	harness.expect(std::find(lines.begin(), lines.end(), L"  driver published FxProperties: no (Equalizer APO creates the effect chain)") != lines.end(),
		"the report tells the reader that this install created the effect chain");
	return requested;
}

TEST_CASE(EngineOrchestrationTests, testInstallWithReceiveWritesAndLoadsTheStateAndReport)
{
	FakeRegistry registry;
	seedRenderDevice(registry);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the render endpoint loads before enabling Send receive");
	DeviceAPOInfo::InstallState& selected = info.getSelectedInstallState();
	selected.allowSilentBufferModification = false;
	selected.receiveFromEndpoints = true;
	selected.resampleReceived = true;
	info.install();

	harness.expect(registry.readValue(childApoKey, receiveFromEndpointsValueName) == L"true",
		"a render endpoint with its post-mix stage stores ReceiveFromEndpoints as true");
	harness.expect(registry.readValue(childApoKey, allowSilentBufferValueName) == L"true",
		"receiving forces silent-buffer modification on even when its separate option was off");
	harness.expect(registry.readValue(childApoKey, resampleReceivedValueName) == L"true",
		"the receiver stores ResampleReceived as true");
	const DeviceInstallReport& report = info.getLastOperationReport();
	harness.expectTrue(report.receiveFromEndpoints, "the install report records the effective Send receiver state");
	const std::vector<std::wstring> lines = report.toLines();
	harness.expect(std::find(lines.begin(), lines.end(),
		L"  receives Send audio: yes (EqualizerAPOHost keeps the endpoint running: started now and at every logon)") != lines.end(),
		"the detailed report says why EqualizerAPOHost runs now and from logon");

	DeviceAPOInfo reloaded(registry);
	harness.require(reloaded.load(testDeviceGuid, otherDeviceGuid), "the receiver reloads after installation");
	harness.expectTrue(reloaded.getCurrentInstallState().receiveFromEndpoints,
		"a fresh load reads ReceiveFromEndpoints back");
	harness.expectTrue(reloaded.getCurrentInstallState().allowSilentBufferModification,
		"a fresh load sees the silent-buffer setting forced by receiving");
	harness.expectTrue(reloaded.getCurrentInstallState().resampleReceived,
		"a fresh load reads ResampleReceived back");
	harness.expectTrue(reloaded.receivesFromEndpoints(),
		"the AbstractAPOInfo query exposes the loaded receiver state");
}

TEST_CASE(EngineOrchestrationTests, testResampleReceivedRequiresLiteralTrueAndPersistsWhileReceiveIsOff)
{
	FakeRegistry registry;
	seedRenderDevice(registry);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the render endpoint loads");
	DeviceAPOInfo::InstallState& selected = info.getSelectedInstallState();
	selected.receiveFromEndpoints = true;
	selected.resampleReceived = true;
	info.install();

	DeviceAPOInfo reloaded(registry);
	harness.require(reloaded.load(testDeviceGuid, otherDeviceGuid), "the resampling receiver reloads");
	reloaded.getSelectedInstallState().receiveFromEndpoints = false;
	reloaded.install();
	harness.expectFalse(registry.valueExists(childApoKey, receiveFromEndpointsValueName),
		"turning receive off removes ReceiveFromEndpoints");
	harness.expect(registry.readValue(childApoKey, resampleReceivedValueName) == L"true",
		"turning receive off preserves ResampleReceived");

	registry.writeValue(childApoKey, resampleReceivedValueName, L"TRUE");
	DeviceAPOInfo nonliteral(registry);
	harness.require(nonliteral.load(testDeviceGuid, otherDeviceGuid), "the nonliteral resampler value loads");
	harness.expectFalse(nonliteral.getCurrentInstallState().resampleReceived,
		"anything other than the literal lowercase true leaves resampling off");
}

TEST_CASE(EngineOrchestrationTests, testReceiveWithoutPostMixWritesNoReceiverValue)
{
	FakeRegistry registry;
	seedRenderDevice(registry);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the render endpoint loads");
	DeviceAPOInfo::InstallState& selected = info.getSelectedInstallState();
	selected.installPostMix = false;
	selected.receiveFromEndpoints = true;
	info.install();

	harness.require(registry.keyExists(childApoKey), "the pre-mix stage still installs");
	harness.expectFalse(registry.valueExists(childApoKey, receiveFromEndpointsValueName),
		"ReceiveFromEndpoints is absent when the resulting installation has no post-mix stage");
	harness.expectFalse(info.getLastOperationReport().receiveFromEndpoints,
		"the report records the effective state rather than the invalid request");
}

TEST_CASE(EngineOrchestrationTests, testReceiveOnCaptureWritesNoReceiverValue)
{
	FakeRegistry registry;
	const std::wstring captureDeviceKey = captureKeyPath L"\\" + testDeviceGuid;
	const std::wstring captureProperties = captureDeviceKey + L"\\Properties";
	registry.seedDword(captureDeviceKey, L"DeviceState", DEVICE_STATE_ACTIVE);
	registry.seedString(captureProperties, connectionValueName, L"Microphone");
	registry.seedString(captureProperties, deviceValueName, L"USB Audio Device");

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the capture endpoint loads");
	DeviceAPOInfo::InstallState& selected = info.getSelectedInstallState();
	selected.receiveFromEndpoints = true;
	info.install();

	harness.require(registry.keyExists(childApoKey), "the capture pre-mix stage installs");
	harness.expectFalse(registry.valueExists(childApoKey, receiveFromEndpointsValueName),
		"a capture endpoint never stores ReceiveFromEndpoints");
	harness.expectFalse(info.getLastOperationReport().receiveFromEndpoints,
		"the capture install report does not claim to receive Send audio");

	DeviceAPOInfo reloaded(registry);
	harness.require(reloaded.load(testDeviceGuid, otherDeviceGuid), "the installed capture endpoint reloads");
	harness.expectFalse(reloaded.getCurrentInstallState().receiveFromEndpoints,
		"loading a capture endpoint never reports it as a receiver");
	harness.expectFalse(reloaded.receivesFromEndpoints(),
		"the abstract receiver query is false for capture too");
}

TEST_CASE(EngineOrchestrationTests, testInstallingWithReceiveOffDeletesTheReceiverValue)
{
	FakeRegistry registry;
	registry.seedString(APP_REGPATH, L"InstallPath", L"C:\\eapo");
	registry.seedString(APP_REGPATH, L"ConfigPath", testDirectory());
	seedRenderDevice(registry);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the render endpoint loads");
	DeviceAPOInfo::InstallState& selected = info.getSelectedInstallState();
	selected.receiveFromEndpoints = true;
	info.install();
	harness.require(registry.valueExists(childApoKey, receiveFromEndpointsValueName),
		"the first install enables receiving");
	harness.require(eapo::asio::AsioRegistration::autoStartRegistered(registry),
		"the receiver makes the resident host start at logon");

	DeviceAPOInfo reloaded(registry);
	harness.require(reloaded.load(testDeviceGuid, otherDeviceGuid), "the enabled receiver reloads before changing its installation");
	reloaded.getSelectedInstallState().receiveFromEndpoints = false;
	// Receiving turned the silent-buffer option on. Left on, it keeps the host
	// for the endpoint's tails (docs/features/tails.md), so it goes off here
	// too and the receiver value's deletion alone decides the Run value.
	reloaded.getSelectedInstallState().allowSilentBufferModification = false;
	reloaded.install();
	harness.expectFalse(registry.valueExists(childApoKey, receiveFromEndpointsValueName),
		"installing the endpoint with receiving off deletes the old value");
	harness.expectFalse(reloaded.getLastOperationReport().receiveFromEndpoints,
		"the second report records receiving as off");
	harness.expectFalse(eapo::asio::AsioRegistration::autoStartRegistered(registry),
		"refreshHostAutoStart sees the value deletion before the transaction commits");
}

TEST_CASE(EngineOrchestrationTests, testSilentBufferOptionKeepsAutoStartAfterReceivingStops)
{
	FakeRegistry registry;
	registry.seedString(APP_REGPATH, L"InstallPath", L"C:\\eapo");
	registry.seedString(APP_REGPATH, L"ConfigPath", testDirectory());
	seedRenderDevice(registry);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the render endpoint loads");
	info.getSelectedInstallState().receiveFromEndpoints = true;
	info.install();

	DeviceAPOInfo reloaded(registry);
	harness.require(reloaded.load(testDeviceGuid, otherDeviceGuid), "the enabled receiver reloads");
	harness.require(reloaded.getCurrentInstallState().allowSilentBufferModification,
		"receiving left the silent-buffer option on");
	reloaded.getSelectedInstallState().receiveFromEndpoints = false;
	reloaded.install();
	harness.expect(registry.readValue(childApoKey, allowSilentBufferValueName) == L"true",
		"the option stays on once receiving stops");
	harness.expect(eapo::asio::AsioRegistration::autoStartRegistered(registry),
		"the host still starts at logon, now to let the endpoint's tails play out");
}

TEST_CASE(EngineOrchestrationTests, testReceiveAutoStartFollowsInstallAndUninstall)
{
	FakeRegistry registry;
	const std::wstring installPath = L"C:\\eapo";
	registry.seedString(APP_REGPATH, L"InstallPath", installPath);
	seedRenderDevice(registry);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the render endpoint loads");
	DeviceAPOInfo::InstallState& selected = info.getSelectedInstallState();
	selected.receiveFromEndpoints = true;
	info.install();

	const std::wstring runKey = eapo::asio::AsioRegistration::autoStartKey();
	const std::wstring runValue = eapo::asio::AsioRegistration::autoStartValueName();
	harness.require(eapo::asio::AsioRegistration::autoStartRegistered(registry),
		"refreshHostAutoStart sees the child key and receiver value written earlier in the install transaction");
	harness.expect(registry.readValue(runKey, runValue) == L"\"" + installPath + L"\\EqualizerAPOHost.exe\" --resident",
		"the Run value starts the resident host from the configured install directory");

	// Keep the parent present after this endpoint's child key is deleted, so the
	// refresh below has to enumerate it and observe that the deleted child is gone.
	const std::wstring otherChild = std::wstring(childApoPath) + L"\\" + otherDeviceGuid;
	registry.seedString(otherChild, versionValueName, installVersion);

	DeviceAPOInfo reloaded(registry);
	harness.require(reloaded.load(testDeviceGuid, otherDeviceGuid), "the installed receiver reloads");
	reloaded.uninstall();
	harness.expectFalse(registry.keyExists(childApoKey), "uninstall deletes the receiver's child key");
	harness.expectFalse(eapo::asio::AsioRegistration::autoStartRegistered(registry),
		"refreshHostAutoStart sees the key deletion and removes the Run value when no ASIO entry remains");
}

TEST_CASE(EngineOrchestrationTests, testInstallThenLoadRoundTripsTheInstallState)
{
	FakeRegistry registry;
	const DeviceAPOInfo::InstallState requested = installOnBareDevice(harness, registry);

	harness.require(registry.keyExists(fxPropertiesKey),
		"install creates the FxProperties key the driver never made, which is what installing on a bare device means");
	harness.expect(registry.readValue(fxPropertiesKey, sfxGuidValueName) == ourPreMixGuid(),
		"the pre-mix APO goes into the SFX slot for the SFX/MFX mode");
	harness.expect(registry.readValue(fxPropertiesKey, mfxGuidValueName) == ourPostMixGuid(),
		"the post-mix APO goes into the MFX slot for the SFX/MFX mode");
	harness.expect(registry.valueExists(fxPropertiesKey, sfxProcessingModesValueName),
		"a slot we populate also needs its processing-mode list, or the audio engine never instantiates the APO");
	harness.expect(registry.readValue(childApoKey, lfxGuidValueName) == APOGUID_NOKEY,
		"the !KEY sentinel records that there was no FxProperties key before us, so uninstall knows to remove the key rather than restore values");

	DeviceAPOInfo reloaded(registry);
	harness.require(reloaded.load(testDeviceGuid, otherDeviceGuid),
		"the device still loads after being installed onto");
	harness.expect(reloaded.isInstalled(),
		"a fresh load has to see the installation the previous object just wrote");
	harness.expectEqual(reloaded.getLastOperationReport().operation == DeviceInstallReport::Operation::None, true,
		"a freshly loaded object has performed no operation, so its report says so instead of describing somebody else's");
	harness.expect(!(reloaded.getCurrentInstallState() != requested),
		"every field of the install state survives the round trip through the registry; a field that is written but never read back would silently reset itself on the next start");
}

// The list a slot we create is registered for: every mode a stream can end
// up in for the direction, not Default alone. A recorder runs in Default; a
// voice-chat app tags its stream Communications and, on a driver that
// declares that mode, would otherwise stream past an SFX listed for Default
// only - the "EQ works in Audacity but not in Discord" shape.
TEST_CASE(EngineOrchestrationTests, testInstallRegistersEveryModeOfTheDirection)
{
	FakeRegistry registry;
	installOnBareDevice(harness, registry);

	const std::vector<std::wstring> sfxModes = registry.readMultiValue(fxPropertiesKey, sfxProcessingModesValueName);
	const std::vector<std::wstring> mfxModes = registry.readMultiValue(fxPropertiesKey, mfxProcessingModesValueName);
	harness.expectEqual(sfxModes.size(), size_t(5),
		"a playback stream slot lists Default, Media, Movie, Communications and Notification");
	harness.expectEqual(mfxModes.size(), size_t(5),
		"the mode slot gets the same five: a mode the list omits is a mode the engine never instantiates the APO for");
	harness.expect(!sfxModes.empty() && sfxModes.front() == defaultProcessingModeValue,
		"Default stays first, the mode every driver has");
	for (const std::wstring& mode : sfxModes)
		harness.expect(mode != L"{9E90EA20-B493-4FD1-A1A8-7E1361A956CF}", "Raw is never listed: raw streams bypass stream effects by design");
}

// A recording endpoint carries the pre-mix APO alone, in the stream slot,
// registered for the capture modes (Default, Communications, Speech).
TEST_CASE(EngineOrchestrationTests, testInstallOnACaptureDeviceFillsTheStreamSlotForTheCaptureModes)
{
	FakeRegistry registry;
	const std::wstring captureDeviceKey = captureKeyPath L"\\" + testDeviceGuid;
	const std::wstring captureProperties = captureDeviceKey + L"\\Properties";
	const std::wstring captureFx = captureDeviceKey + L"\\FxProperties";
	registry.seedDword(captureDeviceKey, L"DeviceState", DEVICE_STATE_ACTIVE);
	registry.seedString(captureProperties, connectionValueName, L"Microphone");
	registry.seedString(captureProperties, deviceValueName, L"USB Audio Device");

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "a capture device with no FxProperties loads");
	harness.expect(info.isInput(), "the device sits below Capture, so it is an input");
	harness.expectFalse(info.hasDriverEffectChain(), "a bare microphone publishes no effect chain");
	harness.expectFalse(info.getCurrentInstallState().installPostMix,
		"a capture endpoint has no post-mix stage to install into");

	DeviceAPOInfo::InstallState& selected = info.getSelectedInstallState();
	selected.installMode = DeviceAPOInfo::INSTALL_SFX_EFX;
	info.install();

	harness.expect(registry.readValue(captureFx, sfxGuidValueName) == ourPreMixGuid(),
		"the pre-mix APO goes into the stream slot of the recording endpoint");
	harness.expectFalse(registry.valueExists(captureFx, efxGuidValueName),
		"no post-mix APO on a recording endpoint, whatever the mode pair says");
	harness.expectFalse(registry.valueExists(captureFx, mfxGuidValueName),
		"and none in the mode slot either");
	const std::vector<std::wstring> modes = registry.readMultiValue(captureFx, sfxProcessingModesValueName);
	harness.expectEqual(modes.size(), size_t(3),
		"a capture stream slot lists Default, Communications and Speech");
	harness.expect(std::find(modes.begin(), modes.end(), std::wstring(L"{98951333-B9CD-48B1-A0A3-FF40682D73F7}")) != modes.end(),
		"Communications is listed: voice-chat apps tag their microphone stream with it");
	harness.expect(std::find(modes.begin(), modes.end(), std::wstring(L"{FC1CFC9B-B9D6-4CFA-B5E0-4BB2166878B2}")) != modes.end(),
		"Speech is listed for assistants and dictation");

	DeviceAPOInfo reloaded(registry);
	harness.require(reloaded.load(testDeviceGuid, otherDeviceGuid), "the installed capture device loads");
	harness.expect(reloaded.isInstalled(), "the stream slot names our APO, so the device reads as installed");
	harness.expect(reloaded.isInput(), "still an input after the install");
	reloaded.uninstall();
	harness.expectFalse(registry.keyExists(captureFx),
		"the key the install created goes away with the uninstall, the microphone is as the driver left it");
}

// The ASIO entry is part of the installation: install with it ticked writes
// the wrapper record and the driver-list entry for the endpoint, a reload
// sees the tick, and the uninstall takes both away with the APO.
TEST_CASE(EngineOrchestrationTests, testInstallWithTheAsioEntryRegistersTheWrapperAndUninstallRemovesIt)
{
	FakeRegistry registry;
	registry.seedString(APP_REGPATH, L"InstallPath", L"C:\\eapo");
	seedRenderDevice(registry);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the device loads");
	harness.expectFalse(info.getCurrentInstallState().asioEntry, "no entry before install");
	DeviceAPOInfo::InstallState& selected = info.getSelectedInstallState();
	selected.installPreMix = true;
	selected.installPostMix = true;
	selected.asioEntry = true;
	info.install();

	const std::wstring wrapperClsid = eapo::asio::AsioRegistration::wrapperClsidFor(testDeviceGuid);
	const std::wstring recordKey = eapo::asio::WrapperRecords::recordKey(wrapperClsid);
	harness.require(registry.keyExists(recordKey), "the wrapper record exists for the endpoint");
	harness.expectEqual(registry.readDWORDValue(recordKey, L"TargetKind"), 1ul, "and is of the WASAPI kind");
	harness.expect(registry.readValue(recordKey, L"RenderEndpoint") == testDeviceGuid, "naming the playback endpoint");
	harness.expectEqual(registry.readDWORDValue(recordKey, L"ProcessOutput"), 1ul, "processing the output");
	harness.expectEqual(registry.readDWORDValue(recordKey, L"ProcessInput"), 0ul, "and not an input it does not have");
	const std::wstring entryBase = eapo::asio::AsioRegistration::endpointTarget(testDeviceGuid, connectionName, deviceName).name;
	const std::wstring entryKey = eapo::asio::AsioRegistration::asioRoot(false) + L"\\" + eapo::asio::AsioRegistration::entryNameFor(entryBase);
	harness.require(registry.keyExists(entryKey), "the driver-list entry exists, named after the device and the endpoint");
	harness.expect(registry.readValue(entryKey, L"CLSID") == wrapperClsid, "and names the wrapper CLSID");
	harness.expect(registry.readValue(eapo::asio::AsioRegistration::classesClsidRoot(false) + L"\\" + wrapperClsid + L"\\InprocServer32", L"") == L"C:\\eapo\\EqualizerAPOAsio.dll",
		"whose class tree points at the wrapper DLL beside the product");
	harness.expect(info.getLastOperationReport().asioEntry == eapo::asio::AsioRegistration::entryNameFor(entryBase), "the report names the entry");

	DeviceAPOInfo reloaded(registry);
	harness.require(reloaded.load(testDeviceGuid, otherDeviceGuid), "the device reloads");
	harness.expectTrue(reloaded.getCurrentInstallState().asioEntry, "a fresh load sees the entry");

	reloaded.uninstall();
	harness.expectFalse(registry.keyExists(recordKey), "the uninstall removes the record");
	harness.expectFalse(registry.keyExists(entryKey), "and the driver-list entry");
	harness.expect(reloaded.getLastOperationReport().asioEntry.empty(), "and the report names no entry");

	// The tick without the APO means nothing: the entry belongs to the installation.
	DeviceAPOInfo again(registry);
	harness.require(again.load(testDeviceGuid, otherDeviceGuid), "the device loads once more");
	again.getSelectedInstallState().installPreMix = false;
	again.getSelectedInstallState().installPostMix = false;
	again.getSelectedInstallState().asioEntry = true;
	again.install();
	harness.expectFalse(registry.keyExists(recordKey), "no APO, no entry");
}

// The endpoint's ASIO entry offers what an ASIO driver row offers: the
// stream mode and its wait, the host at boot, the 32-bit registration, and
// application-facing Float64 samples.
// They reach the record, a reload reads them back, and the one Run value
// follows every entry that asks for it, whichever kind the entry is.
TEST_CASE(EngineOrchestrationTests, testAsioEntryCarriesTheDriverEntryOptions)
{
	// A product directory with the x86 wrapper in it, so the 32-bit
	// registration has a file to point at.
	const std::filesystem::path product = std::filesystem::path(testDirectory()) / L"asio-product";
	std::filesystem::create_directories(product / L"x86");
	std::ofstream(product / L"x86" / L"EqualizerAPOAsio.dll").put('\0');
	const std::wstring installPath = product.wstring();

	FakeRegistry registry;
	registry.seedString(APP_REGPATH, L"InstallPath", installPath);
	seedRenderDevice(registry);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the device loads");
	harness.expectTrue(info.canHostAsio32(), "the x86 wrapper beside the product makes 32-bit hosts possible");
	harness.expectTrue(info.getCurrentInstallState().asioEntryOptions == eapo::asio::EntryOptions{},
		"no entry yet: the options read as the defaults");
	DeviceAPOInfo::InstallState& selected = info.getSelectedInstallState();
	selected.installPreMix = true;
	selected.installPostMix = true;
	selected.asioEntry = true;
	selected.asioEntryOptions.synchronous = true;
	selected.asioEntryOptions.deadlinePercent = 50;
	selected.asioEntryOptions.autoStart = true;
	selected.asioEntryOptions.host32 = true;
	selected.asioEntryOptions.float64Samples = true;
	info.install();

	const std::wstring wrapperClsid = eapo::asio::AsioRegistration::wrapperClsidFor(testDeviceGuid);
	const std::wstring recordKey = eapo::asio::WrapperRecords::recordKey(wrapperClsid);
	harness.require(registry.keyExists(recordKey), "the wrapper record exists");
	harness.expectEqual(registry.readDWORDValue(recordKey, L"Mode"), 0ul, "the buffer is removed (synchronous mode)");
	harness.expectEqual(registry.readDWORDValue(recordKey, L"DeadlinePercent"), 50ul, "with the chosen wait");
	harness.expectEqual(registry.readDWORDValue(recordKey, L"AutoStart"), 1ul, "the host starts at boot");
	harness.expectEqual(registry.readDWORDValue(recordKey, L"Register32"), 1ul, "and 32-bit hosts are asked for");
	harness.expectEqual(registry.readDWORDValue(recordKey, L"Float64Samples"), 1ul,
		"the application gets Float64 samples");
	const std::wstring class32 = eapo::asio::AsioRegistration::classesClsidRoot(true) + L"\\" + wrapperClsid + L"\\InprocServer32";
	harness.require(registry.keyExists(class32), "the 32-bit view has the class tree");
	harness.expect(registry.readValue(class32, L"") == installPath + L"\\x86\\EqualizerAPOAsio.dll",
		"pointing at the x86 wrapper");
	const std::wstring runKey = eapo::asio::AsioRegistration::autoStartKey();
	const std::wstring runValue = eapo::asio::AsioRegistration::autoStartValueName();
	harness.require(eapo::asio::AsioRegistration::autoStartRegistered(registry), "the Run value appears");
	harness.expect(registry.readValue(runKey, runValue) == L"\"" + installPath + L"\\EqualizerAPOHost.exe\" --resident",
		"starting the host beside the product, resident");

	DeviceAPOInfo reloaded(registry);
	harness.require(reloaded.load(testDeviceGuid, otherDeviceGuid), "the device reloads");
	harness.expectTrue(reloaded.getCurrentInstallState().asioEntryOptions == selected.asioEntryOptions,
		"a fresh load reads the options back");
	harness.expectTrue(reloaded.getCurrentInstallState().asioEntryOptions.float64Samples,
		"the fresh load reads Float64Samples back");
	// The Device Selector's checkbox changes this one field. On its own it
	// has to be a pending change, or OK stays hidden and nothing is written.
	harness.expectFalse(reloaded.hasChanges(), "a fresh load has nothing pending");
	reloaded.getSelectedInstallState().asioEntryOptions.float64Samples = false;
	harness.expectTrue(reloaded.hasChanges(), "the Float64 option alone is a pending change");
	reloaded.getSelectedInstallState().asioEntryOptions.float64Samples = true;
	harness.expectFalse(reloaded.hasChanges(), "putting it back leaves nothing pending");

	// Another entry asks for the host at boot too; taking the endpoint's
	// entry away must leave the value for it.
	eapo::asio::WrapperRecord driver;
	driver.wrapperClsid = L"{C0C0C0C0-1111-2222-3333-444444444444}";
	driver.targetClsid = L"{D0D0D0D0-1111-2222-3333-444444444444}";
	driver.targetName = L"Some Interface";
	driver.options.processInput = false;
	driver.autoStart = true;
	eapo::asio::WrapperRecords::write(registry, driver);

	reloaded.getSelectedInstallState().asioEntryOptions.autoStart = false;
	reloaded.getSelectedInstallState().asioEntryOptions.host32 = false;
	harness.expectTrue(reloaded.hasChanges(), "an option change is a pending change");
	reloaded.reinstall();
	harness.expectEqual(registry.readDWORDValue(recordKey, L"AutoStart"), 0ul, "the entry stops asking for the host");
	harness.expectFalse(registry.keyExists(class32), "the 32-bit view goes when it is no longer asked for");
	harness.expectTrue(eapo::asio::AsioRegistration::autoStartRegistered(registry), "the other entry still keeps the Run value");

	eapo::asio::WrapperRecords::remove(registry, driver.wrapperClsid);
	DeviceAPOInfo last(registry);
	harness.require(last.load(testDeviceGuid, otherDeviceGuid), "the device loads once more");
	last.getSelectedInstallState().asioEntryOptions.autoStart = true;
	last.reinstall();
	harness.expectTrue(eapo::asio::AsioRegistration::autoStartRegistered(registry), "asking again brings the value back");
	last.uninstall();
	harness.expectFalse(registry.keyExists(recordKey), "the uninstall removes the record");
	harness.expectFalse(eapo::asio::AsioRegistration::autoStartRegistered(registry),
		"and the Run value, since no entry is left to ask for it");

	std::error_code ignored;
	std::filesystem::remove_all(product, ignored);
}

// Audit #348 C1/TD-32: the wide-message exceptions had no common base and
// did not derive from std::exception, so every call site picked its own set
// of catch clauses and some missed a type. They share WideError now, whose
// what() is the message in UTF-8.
TEST_CASE(EngineOrchestrationTests, testWideErrorsShareOneBase)
{
	auto caughtAsWideError = [](auto thrower) {
		try
		{
			thrower();
		}
		catch (const WideError& e)
		{
			return e.getMessage();
		}
		return std::wstring(L"not caught");
	};
	harness.expect(caughtAsWideError([] { throw RegistryError(L"registry"); }) == L"registry", "RegistryError is a WideError");
	harness.expect(caughtAsWideError([] { throw DeviceException(L"device"); }) == L"device", "DeviceException is a WideError");
	harness.expect(caughtAsWideError([] { throw WindowsServiceError(L"service"); }) == L"service", "WindowsServiceError is a WideError");
	harness.expect(caughtAsWideError([] { throw AccessQueryException(L"access"); }) == L"access", "AccessQueryException is a WideError");

	try
	{
		throw DeviceException(L"\xD55C\xAE00 \xD83D\xDE00 \xD800!");
	}
	catch (const std::exception& e)
	{
		const std::string expected = "\xED\x95\x9C\xEA\xB8\x80 \xF0\x9F\x98\x80 \xEF\xBF\xBD!";
		harness.expect(std::string(e.what()) == expected,
			"what() is UTF-8: Hangul, a surrogate pair, and an unpaired surrogate as U+FFFD");
	}

	FakeRegistry registry;
	DeviceAPOInfo endpoint(registry);
	harness.expectTrue(endpoint.changesNeedAudioRestart(), "an endpoint change needs the audio service restarted");
}

TEST_CASE(EngineOrchestrationTests, testUninstallRemovesTheFxPropertiesKeyItCreated)
{
	FakeRegistry registry;
	installOnBareDevice(harness, registry);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the installed device loads");
	info.uninstall();

	harness.expectFalse(registry.keyExists(fxPropertiesKey),
		"the !KEY sentinel says this installation created FxProperties, and nothing else moved in, so uninstall takes the key away with it");
	harness.expectFalse(registry.keyExists(childApoKey),
		"the per-device Child APOs key is ours alone and goes with the installation");
	harness.expectFalse(registry.keyExists(childApoPath),
		"the Child APOs parent is removed once the last device leaves it, so no empty branch is left in the machine's registry");
	harness.expect(registry.keyExists(propertiesKey),
		"uninstall touches nothing the audio driver owns; the endpoint's own Properties key has to survive");
}

TEST_CASE(EngineOrchestrationTests, testUninstallKeepsFxPropertiesWhenWindowsPutItsOwnSubkeysThere)
{
	FakeRegistry registry;
	installOnBareDevice(harness, registry);

	// Windows 11 24H2 (build 26100) started creating subkeys below
	// FxProperties. RegDeleteKeyExW refuses a key that has subkeys, so the
	// whole-key delete this uninstall used to do threw and left the endpoint
	// pointing at CLSIDs that were about to be unregistered (issue #189).
	registry.seedKey(fxPropertiesKey + L"\\UserDefinedProperties");

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the installed device loads");
	info.uninstall();

	harness.expect(registry.keyExists(fxPropertiesKey),
		"the key has an occupant that is not ours, so it stays; deleting it would take the OS subkey with it");
	harness.expect(registry.keyExists(fxPropertiesKey + L"\\UserDefinedProperties"),
		"the subkey Windows created is not ours to remove");
	harness.expectFalse(registry.valueExists(fxPropertiesKey, sfxGuidValueName),
		"every value this installation wrote is still removed, so the endpoint stops pointing at our APO");
	harness.expectFalse(registry.valueExists(fxPropertiesKey, sfxProcessingModesValueName),
		"the processing-mode list we added is ours too and goes with the GUID");
	harness.expectFalse(registry.valueExists(fxPropertiesKey, fxTitleValueName),
		"the title we wrote is removed, or the endpoint keeps claiming Equalizer APO is on it");

	bool wholeKeyDeleteRefused = false;
	try
	{
		registry.deleteKey(fxPropertiesKey);
	}
	catch (const RegistryError&)
	{
		wholeKeyDeleteRefused = true;
	}
	harness.expect(wholeKeyDeleteRefused,
		"a key with subkeys cannot be deleted at all, which is what makes the keyEmpty guard above load-bearing rather than decorative");
}

// Installs over a driver that already published its own APOs, which is the
// branch that has to back the driver's values up and remember them.
void installOverVendorApos(test::Harness& harness, FakeRegistry& registry)
{
	seedRenderDevice(registry);
	registry.seedString(fxPropertiesKey, lfxGuidValueName, vendorPreMixGuid);
	registry.seedString(fxPropertiesKey, gfxGuidValueName, vendorPostMixGuid);
	// The install refuses a ConfigPath whose folder is missing (#451), so the
	// fixture names the suite's real temporary directory.
	registry.seedString(APP_REGPATH, L"ConfigPath", testDirectory());

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the device loads before installing");

	DeviceAPOInfo::InstallState& selected = info.getSelectedInstallState();
	selected.installPreMix = true;
	selected.installPostMix = true;
	selected.useOriginalAPOPreMix = true;
	selected.useOriginalAPOPostMix = true;
	selected.installMode = DeviceAPOInfo::INSTALL_LFX_GFX;

	info.install();
}

TEST_CASE(EngineOrchestrationTests, testInstallExportsTheDriverValuesBeforeOverwritingThem)
{
	FakeRegistry registry;
	installOverVendorApos(harness, registry);

	harness.requireEqual(registry.exports().size(), size_t(1),
		"overwriting values the audio driver owns is done exactly once and only after they have been exported, so a user can put the device back by hand");
	const FakeRegistry::Export& exported = registry.exports().front();
	harness.expect(exported.key == fxPropertiesKey,
		"the export covers the key being overwritten");
	harness.requireEqual(exported.valueNames.size(), size_t(2),
		"only the values that were actually there are exported; absent slots have nothing to restore");
	harness.requireEqual(exported.values.size(), size_t(2),
		"the export carries one contents entry per exported name");
	harness.expect(exported.valueNames[0] == lfxGuidValueName && exported.valueNames[1] == gfxGuidValueName,
		"the exported names are the two slots the driver had filled");
	harness.expect(exported.values[0] == vendorPreMixGuid && exported.values[1] == vendorPostMixGuid,
		"the exported contents are the driver's GUIDs as they read before the overwrite");
	harness.expect(exported.filePath == WindowsRegistry::deviceBackupDirectory() + L"\\backup_"
			+ deviceName + L"_" + connectionName + L".reg",
		"the backup lands in the protected ProgramData directory, named after the device");

	harness.expect(registry.readValue(childApoKey, lfxGuidValueName) == vendorPreMixGuid,
		"the driver's LFX GUID is copied into the Child APOs key, which is what uninstall restores from");
	harness.expect(registry.readValue(childApoKey, sfxGuidValueName) == APOGUID_NOVALUE,
		"a slot the driver left empty is recorded with the !VALUE sentinel, so uninstall deletes it instead of writing an empty GUID back");
	harness.expect(registry.readValue(childApoKey, preMixChildGuidValueName) == vendorPreMixGuid,
		"asking to keep the original APO chains it behind ours, so its GUID is stored as the pre-mix child");
	harness.expect(registry.readValue(fxPropertiesKey, lfxGuidValueName) == ourPreMixGuid(),
		"our pre-mix APO takes the LFX slot the driver used to hold");
}

TEST_CASE(EngineOrchestrationTests, testUninstallRestoresTheDriverApoGuids)
{
	FakeRegistry registry;
	installOverVendorApos(harness, registry);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the installed device loads");
	info.uninstall();

	harness.expect(registry.keyExists(fxPropertiesKey),
		"the driver owned this key before we arrived, so uninstall must not delete it");
	harness.expect(registry.readValue(fxPropertiesKey, lfxGuidValueName) == vendorPreMixGuid,
		"the driver's pre-mix APO is put back exactly as it was, or the device loses its vendor effects after an uninstall");
	harness.expect(registry.readValue(fxPropertiesKey, gfxGuidValueName) == vendorPostMixGuid,
		"the driver's post-mix APO is put back too");
	harness.expectFalse(registry.valueExists(fxPropertiesKey, sfxGuidValueName),
		"a slot recorded as !VALUE was empty before the install, so restoring it means deleting it, not writing the sentinel into the registry");
	harness.expectFalse(registry.keyExists(childApoKey),
		"the bookkeeping key is removed once its contents have been used");
}

TEST_CASE(EngineOrchestrationTests, testInstallTakesOwnershipWhenFxPropertiesCannotBeCreated)
{
	FakeRegistry registry;
	seedRenderDevice(registry);
	// Some drivers ship an endpoint key whose ACL denies even an administrator
	// the right to add a subkey.
	registry.denyCreateKey(fxPropertiesKey);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the device loads");
	DeviceAPOInfo::InstallState& selected = info.getSelectedInstallState();
	selected.installPreMix = true;
	selected.installPostMix = true;
	info.install();

	harness.requireEqual(registry.takeOwnershipCalls().size(), size_t(1),
		"a denied createKey is recovered from by taking ownership once, not by retrying blindly");
	harness.expect(registry.takeOwnershipCalls().front() == renderDeviceKey,
		"ownership is taken of the endpoint key, because that is the key whose ACL is refusing the new subkey");
	harness.requireEqual(registry.makeWritableCalls().size(), size_t(1),
		"owning the key is not the same as being allowed to write to it, so the ACL is rewritten as well");
	harness.expect(registry.keyExists(fxPropertiesKey),
		"the retry after the permission change is what actually creates the key; without it install would report success having written nothing");
}

// The failure this rework exists for. install() writes our CLSIDs into the
// endpoint last, one slot at a time, so a failure between the two used to leave
// a device with our pre-mix APO and the driver's post-mix APO - and load() then
// reported it as installed, because finding either CLSID is what installed
// means. Nobody, including this program, could describe that endpoint's audio
// chain afterwards.
TEST_CASE(EngineOrchestrationTests, testInstallLeavesTheEndpointAloneWhenAMidwaySlotWriteFails)
{
	FakeRegistry registry;
	seedRenderDevice(registry);
	registry.seedString(fxPropertiesKey, lfxGuidValueName, vendorPreMixGuid);
	registry.seedString(fxPropertiesKey, gfxGuidValueName, vendorPostMixGuid);
	registry.seedString(APP_REGPATH, L"ConfigPath", testDirectory());
	// The post-mix slot refuses the write. On a real machine this is an ACL on
	// that one property, or a driver service holding the key.
	registry.failValueWrite(fxPropertiesKey, gfxGuidValueName);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the device loads before installing");
	DeviceAPOInfo::InstallState& selected = info.getSelectedInstallState();
	selected.installPreMix = true;
	selected.installPostMix = true;
	selected.useOriginalAPOPreMix = true;
	selected.useOriginalAPOPostMix = true;
	selected.installMode = DeviceAPOInfo::INSTALL_LFX_GFX;

	bool threw = false;
	try
	{
		info.install();
	}
	catch (const RegistryError&)
	{
		threw = true;
	}

	harness.expect(threw,
		"a failed install still reports the failure; the transaction changes what it leaves behind, not whether it complains");
	harness.expect(registry.readValue(fxPropertiesKey, lfxGuidValueName) == vendorPreMixGuid,
		"the slot that was written before the failure is put back to the driver's GUID, so the endpoint is not left half ours");
	harness.expect(registry.readValue(fxPropertiesKey, gfxGuidValueName) == vendorPostMixGuid,
		"the slot that refused the write never changed");
	harness.expectFalse(registry.keyExists(childApoKey),
		"the bookkeeping key this install created is gone with it, so no stale record of an installation that never happened survives");
	harness.expectFalse(registry.keyExists(childApoPath),
		"and neither does the parent key it had to create on the way");

	DeviceAPOInfo reloaded(registry);
	harness.require(reloaded.load(testDeviceGuid, otherDeviceGuid),
		"the device still loads after the failed install");
	harness.expectFalse(reloaded.isInstalled(),
		"the state a failed install leaves must not read as installed, which is the failure mode this whole change is about");

	// The report is the only thing a user can send after this: the message box is
	// closed by the time they ask for help, and before this there was nothing in
	// any log to look at.
	const DeviceInstallReport& report = info.getLastOperationReport();
	harness.expectEqual(static_cast<int>(report.outcome), static_cast<int>(DeviceInstallReport::Outcome::Failed),
		"a failed operation reports itself as failed rather than leaving the previous verdict standing");
	harness.expect(!report.failure.empty(),
		"the report carries the registry's own message, which is where the Win32 status is");
	harness.expect(!report.appliedOperations.empty(),
		"and how far it got, so a reader can see which slot it died on");
	harness.expectFalse(report.leftInconsistent(),
		"the rollback finished, so this device is not in the one state that needs a reboot to leave");
	harness.expect(report.fxPropertiesExisted,
		"the report says the driver had published its own FxProperties key, which is what makes the vendor-APO branch the one that ran");
	const std::vector<std::wstring> lines = report.toLines();
	harness.expect(std::find(lines.begin(), lines.end(), L"  driver published FxProperties: yes") != lines.end(),
		"the report names the driver's existing effect chain after a failed install too");
	harness.expectEqual(report.driverSlots.size(), size_t(2),
		"and which slots the driver had filled, taken from what load() found rather than from the state after the failure");
	harness.expect(!report.backupPath.empty(),
		"the export happened before the failure, so its path is in the report - it is the file a user needs to restore the driver's chain by hand");
}

TEST_CASE(EngineOrchestrationTests, testUninstallPutsTheInstallationBackWhenItCannotFinish)
{
	FakeRegistry registry;
	installOverVendorApos(harness, registry);
	// Uninstall restores the driver's slots one at a time. The second one refuses
	// the write, so without a rollback the endpoint would keep our post-mix APO
	// while its pre-mix slot went back to the driver: installed and uninstalled at
	// the same time, and no run of either operation would agree on which.
	registry.failValueWrite(fxPropertiesKey, gfxGuidValueName);

	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "the installed device loads");

	bool threw = false;
	try
	{
		info.uninstall();
	}
	catch (const RegistryError&)
	{
		threw = true;
	}

	harness.expect(threw, "the failed uninstall reports its failure");
	harness.expect(registry.readValue(fxPropertiesKey, lfxGuidValueName) == ourPreMixGuid(),
		"a rolled-back uninstall leaves the installation in place; a device that is neither installed nor uninstalled is the state with no way out");
	harness.expect(registry.readValue(childApoKey, lfxGuidValueName) == vendorPreMixGuid,
		"the record of what the driver had is still there, so a later uninstall can still restore it");
	harness.expect(registry.readValue(childApoKey, versionValueName) == installVersion,
		"including the version stamp, without which load() would treat the installation as a version-1 upgrade candidate");

	DeviceAPOInfo reloaded(registry);
	harness.require(reloaded.load(testDeviceGuid, otherDeviceGuid), "the device loads after the failed uninstall");
	harness.expect(reloaded.isInstalled(),
		"and it reads as installed, which is what it still is");
}

TEST_CASE(EngineOrchestrationTests, testReinstallDoesNotProbeAnEndpoint)
{
	class RejectingProbe final : public EndpointProbe
	{
	public:
		std::wstring defaultEndpointGuid(bool, int) const override
		{
			throw DeviceException(L"unexpected default endpoint query");
		}
		void probeEndpoint(const std::wstring&, bool, const std::wstring&) const override
		{
			throw DeviceException(L"unexpected endpoint activation");
		}
	};
	FakeRegistry registry;
	installOverVendorApos(harness, registry);
	const RejectingProbe probe;
	DeviceAPOInfo info(registry, probe);
	harness.require(info.load(testDeviceGuid, testDeviceGuid), "load with an explicit default never queries COM");
	info.reinstall();
	harness.expect(info.isDefaultDevice(), "registry-only reload retains the known default endpoint");
}

TEST_CASE(EngineOrchestrationTests, testCheckProtectedAudioDGReportsAndFixesTheDisabledFlag)
{
	FakeRegistry registry;
	registry.seedKey(protectedDGKeyPath);

	harness.expectFalse(ApoRegistration::checkProtectedAudioDG(false, registry),
		"with the value absent the protected audio path is still on, and no APO of ours would ever be loaded");
	harness.expectFalse(registry.valueExists(protectedDGKeyPath, protectedDGValueName),
		"asking without fix must not write anything, because the Editor calls it on every start just to warn");

	harness.expectFalse(ApoRegistration::checkProtectedAudioDG(true, registry),
		"the fixing call still reports the state it found, so the caller can tell the user something was changed");
	harness.expectEqual(registry.readDWORDValue(protectedDGKeyPath, protectedDGValueName), 1ul,
		"fixing writes the flag that disables the protected audio path");
	harness.expect(ApoRegistration::checkProtectedAudioDG(false, registry),
		"once the flag is set the check passes and stops nagging");
}
// Audit #348 TD-02: the package uninstall hook stops AudioSrv and then sweeps
// every endpoint. The sweep built the whole list with loadAllInfos outside
// its try, so one endpoint whose values could not be read threw out of the
// hook before any device was cleaned, the DLL was unregistered or the
// service restarted. It now isolates each endpoint: the broken one is
// reported, the healthy one is still cleaned.
TEST_CASE(EngineOrchestrationTests, testUninstallSweepSurvivesAnUnreadableEndpoint)
{
	FakeRegistry registry;
	installOnBareDevice(harness, registry);

	// Sorts before the healthy endpoint, so the sweep meets it first.
	const std::wstring brokenGuid = L"{00000000-0000-0000-0000-000000000001}";
	const std::wstring brokenKey = renderKeyPath L"\\" + brokenGuid;
	registry.seedDword(brokenKey, L"DeviceState", DEVICE_STATE_ACTIVE);
	registry.seedString(brokenKey + L"\\Properties", connectionValueName, connectionName);
	registry.denyRead(brokenKey + L"\\Properties");

	class TestEndpointProbe final : public EndpointProbe
	{
	public:
		std::wstring defaultEndpointGuid(bool, int) const override {return otherDeviceGuid;}
		void probeEndpoint(const std::wstring&, bool, const std::wstring&) const override {}
	};
	const TestEndpointProbe probe;
	std::vector<std::wstring> errors;
	const bool result = DeviceUninstallSweep::run(
		[&](const std::wstring& message) { errors.push_back(message); },
		registry,
		probe);

	harness.expectFalse(result,
		"the sweep reports that one endpoint could not be handled");
	harness.expectEqual(errors.size(), static_cast<size_t>(1),
		"exactly the unreadable endpoint is reported");
	harness.expect(!errors.empty() && errors.front().find(brokenGuid) != std::wstring::npos,
		"the report names the endpoint it could not read");
	harness.expectFalse(registry.keyExists(childApoKey),
		"the healthy endpoint after the broken one is still uninstalled");
	harness.expectFalse(registry.keyExists(fxPropertiesKey),
		"the healthy endpoint's FxProperties created by the install is gone too");
}

// Audit #348: keyExists answers true for a key that refuses to be opened, so
// an endpoint whose FxProperties the driver locked now throws in load()
// instead of loading as one without a driver chain. loadAllInfos has to drop
// that endpoint and keep the rest, because the Editor builds its device list
// without a try and the Device Selector would show an empty one.
TEST_CASE(EngineOrchestrationTests, testLoadAllInfosSkipsAnUnreadableEndpoint)
{
	FakeRegistry registry;
	seedRenderDevice(registry);

	const std::wstring lockedGuid = L"{00000000-0000-0000-0000-000000000001}";
	const std::wstring lockedKey = renderKeyPath L"\\" + lockedGuid;
	registry.seedDword(lockedKey, L"DeviceState", DEVICE_STATE_ACTIVE);
	registry.seedString(lockedKey + L"\\Properties", connectionValueName, connectionName);
	registry.seedString(lockedKey + L"\\Properties", deviceValueName, deviceName);
	registry.seedKey(lockedKey + L"\\FxProperties");
	registry.denyRead(lockedKey + L"\\FxProperties");

	std::vector<std::shared_ptr<AbstractAPOInfo>> infos;
	bool threw = false;
	try
	{
		infos = DeviceAPOInfo::loadAllInfos(false, registry);
	}
	catch (const RegistryError&)
	{
		threw = true;
	}

	harness.expectFalse(threw, "an endpoint whose FxProperties cannot be read does not throw the device list away");
	const auto listed = [&infos](const std::wstring& guid) {
		return std::count_if(infos.begin(), infos.end(), [&guid](const std::shared_ptr<AbstractAPOInfo>& info) {
			return info->getDeviceGuid() == guid;
		});
	};
	harness.expectEqual(listed(testDeviceGuid), std::ptrdiff_t(1), "the readable endpoint is listed");
	harness.expectEqual(listed(lockedGuid), std::ptrdiff_t(0),
		"the locked endpoint is left out rather than offered as one without a driver chain");
}
// A damaged third-party uninstall entry must not abort the Editor's list
// (audit #467 TD-30).
TEST_CASE(EngineOrchestrationTests, testLoadAllInfosSurvivesMissingVoicemeeterUninstallString)
{
	FakeRegistry registry;
	seedRenderDevice(registry);
	registry.seedKey(voicemeeterKeyPath);

	std::vector<std::shared_ptr<AbstractAPOInfo>> infos;
	bool threw = false;
	try
	{
		infos = DeviceAPOInfo::loadAllInfos(false, registry);
	}
	catch (const RegistryError&)
	{
		threw = true;
	}

	harness.expectFalse(threw, "a missing Voicemeeter UninstallString does not throw the device list away");
	harness.expect(std::any_of(infos.begin(), infos.end(), [](const std::shared_ptr<AbstractAPOInfo>& info) {
		return info->getDeviceGuid() == testDeviceGuid;
	}), "the readable endpoint survives the broken Voicemeeter entry");
}
TEST_CASE(EngineOrchestrationTests, testDeviceChangeReturnsOperationsReportsAndFollowUps)
{
	FakeRegistry registry;
	seedRenderDevice(registry);
	DeviceAPOInfo info(registry);
	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "clean endpoint loads");
	harness.expect(info.getSelectedInstallState() == info.getCurrentInstallState(), "load initializes the selection");
	harness.expect(info.kind() == AbstractAPOInfo::Kind::Endpoint, "endpoint kind is typed");
	auto result = DeviceChange::apply({ { planFor(true, deviceFactsOf(info)), &info } }, DeviceChange::Context::Dialog);
	harness.requireEqual(result.devices.size(), size_t(1), "one device result");
	harness.expect(result.devices[0].action == DeviceAction::Install && result.devices[0].error.empty(), "clean endpoint is installed");
	harness.expect(result.devices[0].report.outcome == DeviceInstallReport::Outcome::Succeeded, "install report is returned");
	harness.expect(result.restartAudio && result.startVoicemeeterClient && result.startResidentHost, "dialog follow-ups are returned, not executed");

	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "installed endpoint reloads");
	result = DeviceChange::apply({ { planForHeadlessInstall(deviceFactsOf(info)), &info } }, DeviceChange::Context::HeadlessInstall);
	harness.expect(result.devices[0].action == DeviceAction::Reinstall && result.devices[0].error.empty(), "headless install repairs even an unchanged endpoint");
	harness.expect(result.restartAudio && result.startResidentHost && !result.startVoicemeeterClient, "headless install starts only the resident host");

	harness.require(info.load(testDeviceGuid, otherDeviceGuid), "repaired endpoint reloads");
	result = DeviceChange::apply({ { planFor(false, deviceFactsOf(info)), &info } }, DeviceChange::Context::HeadlessUninstall);
	harness.expect(result.devices[0].action == DeviceAction::Uninstall && result.devices[0].error.empty(), "installed endpoint is uninstalled");
	harness.expect(result.restartAudio && !result.startResidentHost && !result.startVoicemeeterClient, "uninstall only restarts audio");
}

TEST_CASE(EngineOrchestrationTests, testDeviceEnumerationPoliciesKeepReadableEndpoints)
{
	FakeRegistry registry;
	seedRenderDevice(registry);
	registry.seedKey(voicemeeterKeyPath);
	class TestProbe final : public EndpointProbe
	{
	public:
		std::wstring defaultEndpointGuid(bool, int) const override {return otherDeviceGuid;}
		void probeEndpoint(const std::wstring&, bool, const std::wstring&) const override {}
	};
	const TestProbe probe;
	for (const auto policy : { DeviceEnumeration::Unreadable::SkipAndLog, DeviceEnumeration::Unreadable::ReportFailure })
	{
		const auto result = DeviceEnumeration::enumerate(false, registry, probe, policy);
		harness.expectEqual(result.failures.size(), policy == DeviceEnumeration::Unreadable::ReportFailure ? size_t(1) : size_t(0), "policy decides whether the broken registration is reported");
		harness.expect(std::any_of(result.infos.begin(), result.infos.end(), [](const auto& info) {return info->getDeviceGuid() == testDeviceGuid;}), "readable endpoint survives either policy");
	}
}

TEST_CASE(EngineOrchestrationTests, testDeviceChangeWithMissingBackingProduct)
{
	winutil::ComApartment apartment;
	harness.require(apartment.isUsable(), "COM is available for the shortcut fixture");
	FakeRegistry registry;
	const std::wstring link = testDirectory() + L"\\missing-voicemeeter.lnk";
	trackWrittenFile(link);
	VoicemeeterAPOInfo first(L"A1", true, registry, link);
	first.install();
	VoicemeeterAPOInfo info(L"A1", false, registry, link);
	harness.expect(info.kind() == AbstractAPOInfo::Kind::Voicemeeter && info.isBackingProductMissing(), "missing product is a typed state");
	const auto result = DeviceChange::apply({ { planFor(false, deviceFactsOf(info)), &info } }, DeviceChange::Context::Dialog);
	harness.expect(result.devices[0].action == DeviceAction::Uninstall && result.devices[0].error.empty(), "the unchecked strip is removed after its backing product is gone");
	harness.expect(!result.restartAudio && result.startVoicemeeterClient && result.startResidentHost, "removing a strip needs no audio restart but keeps the dialog follow-ups");
}
} // namespace
