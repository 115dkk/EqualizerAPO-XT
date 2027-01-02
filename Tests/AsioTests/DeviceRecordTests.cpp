/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The ASIO device record and its registry vocabulary over the fake
	registry: target enumeration from HKLM\SOFTWARE\ASIO, the derived
	wrapper CLSID, the entry and class trees in both registry views, the
	playback/capture records sharing one wrapper record, and the facts the
	engine host publishes. Nothing here touches the machine's registry, and
	the install directory the records point at is a folder of the test's own.
*/

#include <string>
#include <vector>

#include "asio/AsioRegistration.h"
#include "asio/DriverNameText.h"
#include "asio/LoopbackChannels.h"
#include "asio/PreferredBuffer.h"
#include "asio/StreamEngineSetup.h"
#include "asio/StreamFacts.h"
#include "asio/WrapperRecord.h"
#include "devices/AsioAPOInfo.h"
#include "devices/AsioEntryWriter.h"
#include "devices/DeviceAPOInfo.h"
#include "devices/DevicePlan.h"
#include "services/registry/DeviceAPOInfoKeys.h"
#include "devices/DeviceException.h"
#include "devices/HostAutoStart.h"
#include "runtime/errors/WideError.h"
#include "services/registry/RegistryPaths.h"
#include "Tests/FakeRegistry.h"
#include "Tests/TestDirectory.h"
#include "../TestHarness.h"

using eapo::asio::AsioTarget;
namespace AsioRegistration = eapo::asio::AsioRegistration;

namespace
{
	test::HarnessAccess harness;

	const wchar_t* const toppingClsid = L"{6D241B5E-CF73-4043-A85F-EF11D4670955}";
	const wchar_t* const minidspClsid = L"{466A3ACF-0324-46F9-9A38-FB08FFDD208E}";

	// The InstallPath the records see. Whether the x86 wrapper ships is a
	// file test under it, so it has to be a folder this test owns: on a
	// machine with the product installed, C:\Program Files\EqualizerAPO
	// answered differently (audit #348 TD-73).
	test::TestDirectory& installDirectory()
	{
		static test::TestDirectory directory(L"DeviceRecordTests");
		return directory;
	}

	void seedTargets(test::FakeRegistry& registry)
	{
		const std::wstring root = AsioRegistration::asioRoot(false);
		registry.seedKey(root + L"\\Topping USB Audio Device");
		registry.seedString(root + L"\\Topping USB Audio Device", L"CLSID", toppingClsid);
		registry.seedString(root + L"\\Topping USB Audio Device", L"Description", L"Topping USB Audio Device");
		registry.seedKey(root + L"\\miniDSP ASIO Driver");
		registry.seedString(root + L"\\miniDSP ASIO Driver", L"CLSID", minidspClsid);
		// A stray subkey without a CLSID (some installers leave one) is skipped.
		registry.seedKey(root + L"\\Broken Driver");
		registry.seedKey(APP_REGPATH);
		registry.seedString(APP_REGPATH, L"InstallPath", installDirectory().path());
	}

	TEST_CASE(DeviceRecordTests, testEnumerationAndDerivedIds)
	{
		test::FakeRegistry empty;
		harness.expect(AsioRegistration::enumerateTargets(empty).empty(), "no ASIO key: no targets, no throw");

		test::FakeRegistry registry;
		seedTargets(registry);
		std::vector<AsioTarget> targets = AsioRegistration::enumerateTargets(registry);
		harness.requireEqual(targets.size(), static_cast<size_t>(2), "two targets with a CLSID");
		harness.expect(targets[0].name == L"Topping USB Audio Device" || targets[1].name == L"Topping USB Audio Device", "the Topping target is listed");
		bool descriptionFallsBack = false;
		for (const AsioTarget& target : targets)
		{
			if (target.name == L"miniDSP ASIO Driver")
				descriptionFallsBack = target.description == L"miniDSP ASIO Driver";
		}
		harness.expect(descriptionFallsBack, "a target without Description uses its name");

		const std::wstring wrapper = AsioRegistration::wrapperClsidFor(toppingClsid);
		harness.expectEqual(wrapper.size(), static_cast<size_t>(38), "the wrapper CLSID is a braced GUID string");
		harness.expect(wrapper != toppingClsid, "the wrapper CLSID differs from the target's");
		harness.expect(wrapper == AsioRegistration::wrapperClsidFor(toppingClsid), "the derivation is deterministic");
		harness.expect(wrapper != AsioRegistration::wrapperClsidFor(minidspClsid), "different targets derive different wrappers");
		harness.expect(AsioRegistration::wrapperClsidFor(L"not a guid").empty(), "a malformed target CLSID derives nothing");
		harness.expect(AsioRegistration::wrapperClsidFor(L"Some.ProgID").empty(), "a ProgID is not taken for a CLSID");
		harness.expect(AsioRegistration::entryNameFor(L"Topping USB Audio Device") == L"Topping USB Audio Device (EQ APO XT)", "the entry name carries the suffix");
		harness.expectTrue(AsioRegistration::isWrapperEntry(L"X (EQ APO XT)"), "the suffix is recognized");
		harness.expectFalse(AsioRegistration::isWrapperEntry(L"Topping USB Audio Device"), "a target name is not a wrapper entry");
	}

	TEST_CASE(DeviceRecordTests, testRegisterAndUnregisterBothViews)
	{
		test::FakeRegistry registry;
		seedTargets(registry);
		AsioTarget target;
		target.name = L"Topping USB Audio Device";
		target.clsid = toppingClsid;
		target.description = L"Topping USB Audio Device";
		const std::wstring wrapper = AsioRegistration::wrapperClsidFor(toppingClsid);

		AsioRegistration::registerWrapper(registry, target, L"C:\\eapo\\EqualizerAPOAsio.dll", L"C:\\eapo\\x86\\EqualizerAPOAsio.dll");
		const std::wstring entry64 = AsioRegistration::asioRoot(false) + L"\\Topping USB Audio Device (EQ APO XT)";
		const std::wstring entry32 = AsioRegistration::asioRoot(true) + L"\\Topping USB Audio Device (EQ APO XT)";
		harness.expect(registry.readValue(entry64, L"CLSID") == wrapper, "the 64-bit entry names the wrapper CLSID");
		harness.expect(registry.readValue(entry32, L"CLSID") == wrapper, "the 32-bit entry names the same CLSID");
		harness.expect(registry.readValue(entry64, L"Description") == L"Topping USB Audio Device (EQ APO XT)", "the description carries the suffix");
		harness.expect(registry.readValue(AsioRegistration::classesClsidRoot(false) + L"\\" + wrapper + L"\\InprocServer32", L"") == L"C:\\eapo\\EqualizerAPOAsio.dll", "the 64-bit class tree points at the 64-bit DLL");
		harness.expect(registry.readValue(AsioRegistration::classesClsidRoot(true) + L"\\" + wrapper + L"\\InprocServer32", L"") == L"C:\\eapo\\x86\\EqualizerAPOAsio.dll", "the WOW6432Node class tree points at the 32-bit DLL");
		harness.expect(registry.readValue(AsioRegistration::classesClsidRoot(false) + L"\\" + wrapper + L"\\InprocServer32", L"ThreadingModel") == L"Both", "ThreadingModel Both");
		harness.expectTrue(AsioRegistration::wrapperRegistered(registry, target), "wrapperRegistered sees the entry");
		harness.expectEqual(AsioRegistration::enumerateTargets(registry).size(), static_cast<size_t>(2), "the wrapper entry is not enumerated as a target");

		AsioRegistration::registerWrapper(registry, target, L"C:\\eapo\\EqualizerAPOAsio.dll", L"C:\\eapo\\x86\\EqualizerAPOAsio.dll");
		harness.expect(true, "registering twice is fine");

		AsioRegistration::unregisterWrapper(registry, target);
		harness.expectFalse(registry.keyExists(entry64), "the 64-bit entry is gone");
		harness.expectFalse(registry.keyExists(entry32), "the 32-bit entry is gone");
		harness.expectFalse(registry.keyExists(AsioRegistration::classesClsidRoot(false) + L"\\" + wrapper), "the 64-bit class tree is gone");
		harness.expectFalse(registry.keyExists(AsioRegistration::classesClsidRoot(true) + L"\\" + wrapper), "the WOW6432Node class tree is gone");
		AsioRegistration::unregisterWrapper(registry, target);
		harness.expect(true, "unregistering twice is fine");

		// Without a 32-bit DLL only the 64-bit view is written.
		AsioRegistration::registerWrapper(registry, target, L"C:\\eapo\\EqualizerAPOAsio.dll", L"");
		harness.expectTrue(registry.keyExists(entry64), "64-bit entry without a 32-bit DLL");
		harness.expectFalse(registry.keyExists(entry32), "no 32-bit entry without a 32-bit DLL");
		AsioRegistration::unregisterWrapper(registry, target);
	}

	TEST_CASE(DeviceRecordTests, testEntryOptionRegistryNamesAndEncodingsStayCompatible)
	{
		test::FakeRegistry registry;
		eapo::asio::WrapperRecord record;
		record.wrapperClsid = L"{11111111-2222-3333-4444-555555555555}";
		record.targetClsid = toppingClsid;
		eapo::asio::EntryOptions options;
		options.synchronous = true;
		options.deadlinePercent = 75;
		options.autoStart = true;
		options.host32 = true;
		options.float64Samples = true;
		options.allowResampling = true;
		eapo::asio::WrapperRecords::setEntryOptions(record, options);
		eapo::asio::WrapperRecords::write(registry, record);

		const std::wstring key = eapo::asio::WrapperRecords::recordKey(record.wrapperClsid);
		const std::vector<std::wstring> names = registry.enumValues(key);
		const auto hasExactName = [&names](const wchar_t* name) {
			return std::find(names.begin(), names.end(), name) != names.end();
		};
		harness.expectTrue(hasExactName(L"Mode"), "the synchronous option keeps the Mode value name");
		harness.expectTrue(hasExactName(L"DeadlinePercent"), "the wait option keeps the DeadlinePercent value name");
		harness.expectTrue(hasExactName(L"AutoStart"), "the startup option keeps the AutoStart value name");
		harness.expectTrue(hasExactName(L"Register32"), "the 32-bit option keeps the Register32 value name");
		harness.expectTrue(hasExactName(L"Float64Samples"), "the sample option keeps the Float64Samples value name");
		harness.expectTrue(hasExactName(L"AllowResampling"), "the rate option keeps the AllowResampling value name");
		harness.expectEqual(registry.readDWORDValue(key, L"Mode"), 0ul, "synchronous is the DWORD Mode 0");
		harness.expectEqual(registry.readDWORDValue(key, L"DeadlinePercent"), 75ul, "the wait share is a DWORD percentage");
		harness.expectEqual(registry.readDWORDValue(key, L"AutoStart"), 1ul, "startup is the DWORD one");
		harness.expectEqual(registry.readDWORDValue(key, L"Register32"), 1ul, "32-bit registration is the DWORD one");
		harness.expectEqual(registry.readDWORDValue(key, L"Float64Samples"), 1ul, "Float64 samples are the DWORD one");
		harness.expectEqual(registry.readDWORDValue(key, L"AllowResampling"), 1ul, "resampling is the DWORD one");
	}

	TEST_CASE(DeviceRecordTests, testLoopbackChannelCountIsSharedByTheUsersEntries)
	{
		namespace channels = eapo::asio::LoopbackChannels;
		test::FakeRegistry registry;
		const std::wstring key = USER_REGPATH L"\\ASIO";
		harness.expectEqual(channels::read(registry), 0u, "no user ASIO key means no extra channels");
		channels::write(registry, 3);
		harness.expectEqual(channels::read(registry), 3u, "three loopback pairs round-trip");
		harness.require(registry.keyExists(key), "the writer creates the user's ASIO key");
		registry.writeDWORDValue(key, L"LoopbackChannels", 99);
		harness.expectEqual(channels::read(registry), 8u, "an excessive saved count reads as eight pairs");
		registry.writeValue(key, L"LoopbackChannels", L"3");
		harness.expectEqual(channels::read(registry), 0u, "a string is not a loopback channel count");
		channels::write(registry, 99);
		harness.expectEqual(registry.readDWORDValue(key, L"LoopbackChannels"), 8ul, "the writer stores at most eight pairs");
		registry.deleteValue(key, L"LoopbackChannels");
		harness.expectEqual(channels::read(registry), 0u, "a missing count disables the extra channels");
	}

	TEST_CASE(DeviceRecordTests, testPreferredBufferIsSharedByTheUsersEntries)
	{
		namespace buffer = eapo::asio::PreferredBuffer;
		test::FakeRegistry registry;
		const std::wstring key = USER_REGPATH L"\\ASIO";
		harness.expectEqual(buffer::read(registry), 0u, "no user ASIO key leaves the choice to the device");
		buffer::write(registry, 512);
		harness.expectEqual(buffer::read(registry), 512u, "the preferred buffer round-trips");
		harness.expect(registry.keyExists(key), "the buffer writer creates the user's ASIO key");
		registry.seedDword(key, L"BufferFrames", 192);
		harness.expectEqual(buffer::read(registry), 0u, "ignore a size outside the list");
		buffer::write(registry, 192);
		harness.expectEqual(registry.readDWORDValue(key, L"BufferFrames"), 0ul, "an invalid size is stored as zero");
		registry.writeValue(key, L"BufferFrames", L"256");
		harness.expectEqual(buffer::read(registry), 0u, "a string is not a buffer size");
		registry.deleteValue(key, L"BufferFrames");
		harness.expectEqual(buffer::read(registry), 0u, "a missing size restores the device preference");
		registry.writeDWORDValue(key, L"BufferFrames", 256);
		registry.denyRead(key);
		harness.expectEqual(buffer::read(registry), 0u, "an unreadable size restores the device preference");
	}

	TEST_CASE(DeviceRecordTests, testAnyWrapperEntryNeedsAMachineRecord)
	{
		namespace records = eapo::asio::WrapperRecords;
		test::FakeRegistry registry;
		seedTargets(registry);
		harness.expectFalse(records::hasAnyEntry(registry), "target drivers alone are not wrapper entries");
		registry.createKey(records::rootKey());
		harness.expectFalse(records::hasAnyEntry(registry), "an empty record key has no entries");
		const std::wstring wrapper = AsioRegistration::wrapperClsidFor(toppingClsid);
		registry.createKey(records::recordKey(wrapper));
		harness.expectTrue(records::hasAnyEntry(registry), "one subkey is enough without reading its values");
		records::remove(registry, wrapper);
		harness.expectFalse(records::hasAnyEntry(registry), "removing the last record leaves no entries");
	}

	TEST_CASE(DeviceRecordTests, testLoopbackOptionRoundTripsAndAnOlderRecordDefaultsToOff)
	{
		test::FakeRegistry registry;
		eapo::asio::WrapperRecord record;
		record.wrapperClsid = L"{11111111-2222-3333-4444-555555555556}";
		record.targetClsid = toppingClsid;
		record.options.loopback = 2;
		eapo::asio::WrapperRecords::write(registry, record);

		const std::wstring key = eapo::asio::WrapperRecords::recordKey(record.wrapperClsid);
		harness.expectEqual(registry.readDWORDValue(key, L"Loopback"), 2ul, "after-config loopback is the DWORD two");
		eapo::asio::WrapperRecord back;
		harness.require(eapo::asio::WrapperRecords::read(registry, record.wrapperClsid, back), "the loopback record reads back");
		harness.expectEqual(back.options.loopback, 2u, "the loopback option round-trips");

		const std::wstring oldClsid = L"{11111111-2222-3333-4444-555555555557}";
		const std::wstring oldKey = eapo::asio::WrapperRecords::recordKey(oldClsid);
		registry.seedKey(oldKey);
		registry.seedString(oldKey, L"TargetClsid", toppingClsid);
		eapo::asio::WrapperRecord old;
		harness.require(eapo::asio::WrapperRecords::read(registry, oldClsid, old), "a record without Loopback reads");
		harness.expectEqual(old.options.loopback, 0u, "a record without Loopback keeps loopback off");
	}

	TEST_CASE(DeviceRecordTests, testInputReserveRoundTripsAndAnOlderRecordDefaultsToOff)
	{
		test::FakeRegistry registry;
		eapo::asio::WrapperRecord record;
		record.wrapperClsid = AsioRegistration::wrapperClsidFor(toppingClsid);
		record.targetClsid = toppingClsid;
		const std::wstring key = eapo::asio::WrapperRecords::recordKey(record.wrapperClsid);
		eapo::asio::EntryOptions options;
		harness.expectFalse(options.inputReserve, "a new entry has no input reserve");
		for (const bool enabled : {false, true})
		{
			options.inputReserve = enabled;
			eapo::asio::WrapperRecords::setEntryOptions(record, options);
			eapo::asio::WrapperRecords::write(registry, record);
			harness.expectEqual(registry.readDWORDValue(key, L"InputReserve"), enabled ? 1ul : 0ul, "the input reserve is a boolean DWORD");
			eapo::asio::WrapperRecord back;
			harness.require(eapo::asio::WrapperRecords::read(registry, record.wrapperClsid, back), "the input reserve record reads back");
			harness.expectEqual(back.options.inputReserve, enabled, "the stream keeps the input reserve option");
			harness.expectEqual(eapo::asio::WrapperRecords::entryOptions(back).inputReserve, enabled, "the entry keeps the input reserve option");
			harness.require(eapo::asio::WrapperRecords::parseEntryOptionText(back.options, L"reserve", enabled ? L"0" : L"1"),
				"the probe factory accepts reserve");
			harness.expectEqual(back.options.inputReserve, !enabled, "the factory text switches the input reserve on and off");
		}
		registry.deleteValue(key, L"InputReserve");
		harness.require(eapo::asio::WrapperRecords::read(registry, record.wrapperClsid, record), "a record without InputReserve reads");
		harness.expectFalse(record.options.inputReserve, "a record without InputReserve has no reserve");
	}

	TEST_CASE(DeviceRecordTests, testStreamWaitLimits)
	{
		test::FakeRegistry registry;
		const auto clsid = AsioRegistration::wrapperClsidFor(toppingClsid);
		const auto key = eapo::asio::WrapperRecords::recordKey(clsid);
		registry.seedKey(key);
		registry.seedString(key, L"TargetClsid", toppingClsid);
		eapo::asio::WrapperRecord record;
		harness.require(eapo::asio::WrapperRecords::read(registry, clsid, record), "read a record without a ready timeout");
		harness.expectEqual(record.options.readyTimeoutMs, 20000u, "a cold start gets twenty seconds by default");
		registry.writeDWORDValue(key, L"ReadyTimeoutMs", 0xfffffffful);
		harness.require(eapo::asio::WrapperRecords::read(registry, clsid, record), "read an excessive ready timeout");
		harness.expectEqual(record.options.readyTimeoutMs, 60000u, "the registry cannot make the host wait indefinitely");
		harness.expectEqual(registry.readDWORDValue(key, L"ReadyTimeoutMs"), 0xfffffffful, "reading preserves the stored timeout");

		eapo::asio::StreamOptions text;
		harness.expect(eapo::asio::WrapperRecords::parseEntryOptionText(text, L"ready", L"60001"), "the factory accepts ready");
		harness.expectEqual(text.readyTimeoutMs, 60000u, "the text timeout stops at one minute");
		harness.expect(eapo::asio::WrapperRecords::parseEntryOptionText(text, L"deadline", L"1000001"), "the factory accepts deadline");
		harness.expectEqual(text.deadlineUs, 1000000u, "the text deadline stops at one second");
	}

	TEST_CASE(DeviceRecordTests, testApplyingAndReinstallingAnEndpointAsioEntryKeepHandSetTimingValues)
	{
		test::FakeRegistry registry;
		const std::wstring endpoint = L"{A6974EEF-CBB1-4E81-B9CA-34B91FFF5279}";
		const std::wstring endpointKey = std::wstring(renderKeyPath) + L"\\" + endpoint;
		registry.seedString(APP_REGPATH, L"InstallPath", installDirectory().path());
		registry.seedDword(endpointKey, L"DeviceState", 1);
		registry.seedString(endpointKey + L"\\Properties", connectionValueName, L"Speakers");
		registry.seedString(endpointKey + L"\\Properties", deviceValueName, L"TOPPING USB DAC");

		DeviceAPOInfo first(registry);
		harness.require(first.load(endpoint, toppingClsid), "the endpoint loads before its first install");
		DeviceAPOInfo::InstallState& firstSelection = first.getSelectedInstallState();
		firstSelection.installPreMix = true;
		firstSelection.installPostMix = true;
		firstSelection.asioEntry = true;
		first.install();

		const std::wstring recordKey = eapo::asio::WrapperRecords::recordKey(
			eapo::asio::AsioRegistration::wrapperClsidFor(endpoint));
		registry.writeDWORDValue(recordKey, L"DeadlineUs", 4321);
		registry.writeDWORDValue(recordKey, L"ReadyTimeoutMs", 8765);
		registry.writeDWORDValue(recordKey, L"LingerMs", 9876);

		DeviceAPOInfo applied(registry);
		harness.require(applied.load(endpoint, toppingClsid), "the installed endpoint reloads for an apply");
		applied.getSelectedInstallState().asioEntryOptions.allowResampling = true;
		applied.install();
		harness.expectEqual(registry.readDWORDValue(recordKey, L"DeadlineUs"), 4321ul,
			"applying the entry keeps its hand-set deadline");
		harness.expectEqual(registry.readDWORDValue(recordKey, L"ReadyTimeoutMs"), 8765ul,
			"applying the entry keeps its hand-set ready timeout");
		harness.expectEqual(registry.readDWORDValue(recordKey, L"LingerMs"), 9876ul,
			"applying the entry keeps its hand-set linger time");
		harness.expectEqual(registry.readDWORDValue(recordKey, L"AllowResampling"), 1ul,
			"applying the entry stores the selected option");

		registry.writeDWORDValue(recordKey, L"DeadlineUs", 4321);
		registry.writeDWORDValue(recordKey, L"ReadyTimeoutMs", 8765);
		registry.writeDWORDValue(recordKey, L"LingerMs", 9876);
		DeviceAPOInfo reinstalled(registry);
		harness.require(reinstalled.load(endpoint, toppingClsid), "the endpoint reloads for a reinstall");
		reinstalled.getSelectedInstallState().asioEntryOptions.float64Samples = true;
		reinstalled.reinstall();
		harness.expectEqual(registry.readDWORDValue(recordKey, L"DeadlineUs"), 4321ul,
			"reinstalling the entry keeps its hand-set deadline");
		harness.expectEqual(registry.readDWORDValue(recordKey, L"ReadyTimeoutMs"), 8765ul,
			"reinstalling the entry keeps its hand-set ready timeout");
		harness.expectEqual(registry.readDWORDValue(recordKey, L"LingerMs"), 9876ul,
			"reinstalling the entry keeps its hand-set linger time");
		harness.expectEqual(registry.readDWORDValue(recordKey, L"Float64Samples"), 1ul,
			"reinstalling the entry stores the selected option");
	}

	// #575: a playback endpoint's ASIO entry offers a recording endpoint of
	// another device as its inputs. The pairing is the record's
	// CaptureEndpoint; the inputs reach the application unprocessed.
	TEST_CASE(DeviceRecordTests, testPlaybackEntryRecordsWhereItsInputsComeFrom)
	{
		test::FakeRegistry registry;
		const std::wstring dac = L"{A6974EEF-CBB1-4E81-B9CA-34B91FFF5279}";
		const std::wstring microphone = L"{0F1E2D3C-4B5A-4978-8695-A4B3C2D1E0F0}";
		const std::wstring dacKey = std::wstring(renderKeyPath) + L"\\" + dac;
		registry.seedString(APP_REGPATH, L"InstallPath", installDirectory().path());
		registry.seedDword(dacKey, L"DeviceState", 1);
		registry.seedString(dacKey + L"\\Properties", connectionValueName, L"Speakers");
		registry.seedString(dacKey + L"\\Properties", deviceValueName, L"TOPPING USB DAC");

		DeviceAPOInfo first(registry);
		harness.require(first.load(dac, toppingClsid), "the playback endpoint loads before its install");
		DeviceAPOInfo::InstallState& selection = first.getSelectedInstallState();
		selection.installPreMix = true;
		selection.installPostMix = true;
		selection.asioEntry = true;
		selection.asioInputsFrom = microphone;
		first.install();
		const std::wstring recordKey = eapo::asio::WrapperRecords::recordKey(AsioRegistration::wrapperClsidFor(dac));
		harness.expect(registry.readValue(recordKey, L"RenderEndpoint") == dac, "the entry plays to the playback endpoint");
		harness.expect(registry.readValue(recordKey, L"CaptureEndpoint") == microphone, "the entry records from the chosen recording endpoint");
		harness.expectEqual(registry.readDWORDValue(recordKey, L"ProcessInput"), 0ul, "the inputs are not processed");
		harness.expectEqual(registry.readDWORDValue(recordKey, L"ProcessOutput"), 1ul, "the outputs are processed as before");

		DeviceAPOInfo reloaded(registry);
		harness.require(reloaded.load(dac, toppingClsid), "the installed playback endpoint reloads");
		harness.expect(reloaded.getCurrentInstallState().asioInputsFrom == microphone, "reading the entry back finds where its inputs come from");
		harness.expectFalse(reloaded.hasChanges(), "the reloaded selection matches what is installed");
		reloaded.getSelectedInstallState().asioInputsFrom.clear();
		harness.expect(reloaded.hasChanges(), "clearing the inputs alone is a change to apply");
		harness.expect(planFor(true, deviceFactsOf(reloaded)).action == DeviceAction::Reinstall,
			"the Device Selector's OK reinstalls the endpoint for that change");
		reloaded.reinstall();
		harness.expect(registry.valueExists(recordKey, L"CaptureEndpoint") && registry.readValue(recordKey, L"CaptureEndpoint").empty(),
			"installing without inputs clears the recording endpoint");
		harness.expect(registry.readValue(recordKey, L"RenderEndpoint") == dac, "the entry still plays to the playback endpoint");
	}

	TEST_CASE(DeviceRecordTests, testRecordingEntryIgnoresTheInputsField)
	{
		test::FakeRegistry registry;
		const std::wstring microphone = L"{0F1E2D3C-4B5A-4978-8695-A4B3C2D1E0F0}";
		const std::wstring microphoneKey = std::wstring(captureKeyPath) + L"\\" + microphone;
		registry.seedString(APP_REGPATH, L"InstallPath", installDirectory().path());
		registry.seedDword(microphoneKey, L"DeviceState", 1);
		registry.seedString(microphoneKey + L"\\Properties", connectionValueName, L"Microphone");
		registry.seedString(microphoneKey + L"\\Properties", deviceValueName, L"UMIK-2");

		DeviceAPOInfo info(registry);
		harness.require(info.load(microphone, minidspClsid), "the recording endpoint loads before its install");
		harness.require(info.isInput(), "the endpoint is a recording endpoint");
		DeviceAPOInfo::InstallState& selection = info.getSelectedInstallState();
		selection.installPreMix = true;
		selection.asioEntry = true;
		selection.asioInputsFrom = L"{A6974EEF-CBB1-4E81-B9CA-34B91FFF5279}";
		info.install();
		const std::wstring recordKey = eapo::asio::WrapperRecords::recordKey(AsioRegistration::wrapperClsidFor(microphone));
		harness.expect(registry.readValue(recordKey, L"CaptureEndpoint") == microphone, "a recording entry records from its own endpoint");
		harness.expect(registry.readValue(recordKey, L"RenderEndpoint").empty(), "a recording entry plays to nothing");
		harness.expectEqual(registry.readDWORDValue(recordKey, L"ProcessInput"), 1ul, "a recording entry processes its inputs as before");
		harness.expectEqual(registry.readDWORDValue(recordKey, L"ProcessOutput"), 0ul, "a recording entry has no outputs to process");
	}

	// The second kind of record: a WASAPI endpoint as the target. The kind
	// and both endpoint GUIDs survive the registry, an old record without
	// the values reads as a driver record, and the endpoint target names its
	// entry after the device without characters a key cannot carry.
	// #575: REW and Adobe Audition could not load an entry whose name held
	// Cyrillic letters ("Eitr 2 - <Cyrillic> (EQ APO XT)"); an endpoint's
	// entry name is printable ASCII, and an ASCII name keeps its exact form.
	TEST_CASE(DeviceRecordTests, testEndpointEntryNamesAreAscii)
	{
		const std::wstring endpoint = L"{A6974EEF-CBB1-4E81-B9CA-34B91FFF5279}";
		const bool icu = eapo::asio::drivername::detail::Icu::instance().open != nullptr;
		const AsioTarget russian = AsioRegistration::endpointTarget(endpoint, L"\u0414\u0438\u043d\u0430\u043c\u0438\u043a", L"Eitr 2");
		harness.expect(russian.name == (icu ? L"Eitr 2 - Dinamik" : L"Eitr 2"), "a Cyrillic connection name is transliterated");
		harness.expect(russian.description == russian.name, "the description is the same ASCII name");
		harness.expect(AsioRegistration::endpointTarget(endpoint, L"Speakers", L"TOPPING  USB DAC").name == L"TOPPING  USB DAC - Speakers",
			"an ASCII name keeps its exact form");
		harness.expect(AsioRegistration::endpointTarget(endpoint, L"\u2605", L"\u2606").name == L"Endpoint A6974EEF",
			"a name of which nothing is left becomes Endpoint and the GUID's first group");
	}

	TEST_CASE(DeviceRecordTests, testRegisterNumbersANameAnotherDriverUses)
	{
		test::FakeRegistry registry;
		const std::wstring other = AsioRegistration::asioRoot(false) + L"\\Eitr 2 - Dinamik (EQ APO XT)";
		registry.seedString(other, L"CLSID", L"{11111111-2222-4333-8444-555555555555}");
		const AsioTarget target = AsioRegistration::endpointTarget(L"{A6974EEF-CBB1-4E81-B9CA-34B91FFF5279}", L"Dinamik", L"Eitr 2");
		const std::wstring written = AsioRegistration::registerWrapper(registry, target, L"C:\\eapo\\EqualizerAPOAsio.dll", L"");
		harness.expect(written == L"Eitr 2 - Dinamik 2 (EQ APO XT)", "the name gets the next number");
		harness.expect(registry.readValue(other, L"CLSID") == L"{11111111-2222-4333-8444-555555555555}", "the other driver's entry is untouched");
		const std::wstring mine = AsioRegistration::asioRoot(false) + L"\\" + written;
		harness.expect(registry.readValue(mine, L"CLSID") == AsioRegistration::wrapperClsidFor(target.clsid), "the numbered entry points at this wrapper");
		harness.expect(registry.readValue(mine, L"Description") == L"Eitr 2 - Dinamik 2 (EQ APO XT)", "its description carries the number");
		harness.expectTrue(AsioRegistration::wrapperRegistered(registry, target), "wrapperRegistered finds it by CLSID");
		harness.expect(AsioRegistration::registerWrapper(registry, target, L"C:\\eapo\\EqualizerAPOAsio.dll", L"") == written,
			"registering again keeps the numbered name");

		// Every number taken by another driver: nothing is overwritten.
		test::FakeRegistry full;
		const AsioTarget crowded = AsioRegistration::endpointTarget(L"{0F1E2D3C-4B5A-4978-8695-A4B3C2D1E0F0}", L"Dinamik", L"Eitr 2");
		const std::wstring stranger = L"{11111111-2222-4333-8444-555555555555}";
		full.seedString(AsioRegistration::asioRoot(false) + L"\\" + AsioRegistration::entryNameFor(crowded.name), L"CLSID", stranger);
		for (int number = 2; number < 100; number++)
			full.seedString(AsioRegistration::asioRoot(false) + L"\\" + AsioRegistration::entryNameFor(crowded.name + L" " + std::to_wstring(number)), L"CLSID", stranger);
		bool refused = false;
		try
		{
			AsioRegistration::registerWrapper(full, crowded, L"C:\\eapo\\EqualizerAPOAsio.dll", L"");
		}
		catch (const WideError&)
		{
			refused = true;
		}
		harness.expect(refused, "no free name refuses the registration");
		harness.expect(full.readValue(AsioRegistration::asioRoot(false) + L"\\" + AsioRegistration::entryNameFor(crowded.name + L" 99"), L"CLSID") == stranger,
			"and the last numbered entry still points at the other driver");
	}

	// #575: an entry written before the names were ASCII is replaced, not
	// left beside the new one, when the Device Selector writes the entry again.
	TEST_CASE(DeviceRecordTests, testWriteEntryReplacesAnOldNonAsciiName)
	{
		test::FakeRegistry registry;
		const std::wstring endpoint = L"{A6974EEF-CBB1-4E81-B9CA-34B91FFF5279}";
		const std::wstring wrapper = AsioRegistration::wrapperClsidFor(endpoint);
		const std::wstring old = AsioRegistration::asioRoot(false) + L"\\Eitr 2 - \u0414\u0438\u043d\u0430\u043c\u0438\u043a (EQ APO XT)";
		registry.seedString(old, L"CLSID", wrapper);
		const AsioTarget target = AsioRegistration::endpointTarget(endpoint, L"\u0414\u0438\u043d\u0430\u043c\u0438\u043a", L"Eitr 2");
		eapo::asio::WrapperRecord record;
		record.wrapperClsid = wrapper;
		record.targetKind = eapo::asio::TargetKind::WasapiExclusive;
		record.targetClsid = endpoint;
		record.targetName = target.name;
		record.renderEndpoint = endpoint;
		record.options.processOutput = true;
		const std::wstring written = AsioEntryWriter::writeEntry(registry, target, record, L"C:\\eapo");
		harness.expectFalse(registry.keyExists(old), "the entry with the old name is gone");
		harness.expect(written == AsioRegistration::entryNameFor(target.name), "the entry is written under the ASCII name");
		harness.expect(registry.readValue(AsioRegistration::asioRoot(false) + L"\\" + written, L"CLSID") == wrapper, "and points at the wrapper");
	}

	// #575: two endpoints whose names reduce to the same ASCII name. Writing
	// or removing the second one's entry must leave the first one's alone.
	TEST_CASE(DeviceRecordTests, testSameAsciiNameKeepsTheOtherEndpointsEntry)
	{
		test::FakeRegistry registry;
		const std::wstring latin = L"{A6974EEF-CBB1-4E81-B9CA-34B91FFF5279}";
		const std::wstring cyrillic = L"{0F1E2D3C-4B5A-4978-8695-A4B3C2D1E0F0}";
		const AsioTarget first = AsioRegistration::endpointTarget(latin, L"Dinamik", L"Eitr 2");
		const AsioTarget second = AsioRegistration::endpointTarget(cyrillic, L"\u0414\u0438\u043d\u0430\u043c\u0438\u043a", L"Eitr 2");
		if (second.name != first.name)
		{
			harness.skip("SameAsciiName requires ICU for matching transliterations");
			return;
		}
		auto recordFor = [](const AsioTarget& target) {
			eapo::asio::WrapperRecord record;
			record.wrapperClsid = AsioRegistration::wrapperClsidFor(target.clsid);
			record.targetKind = eapo::asio::TargetKind::WasapiExclusive;
			record.targetClsid = target.clsid;
			record.targetName = target.name;
			record.renderEndpoint = target.clsid;
			record.options.processOutput = true;
			return record;
		};
		const std::wstring firstName = AsioEntryWriter::writeEntry(registry, first, recordFor(first), L"C:\\eapo");
		const std::wstring firstKey = AsioRegistration::asioRoot(false) + L"\\" + firstName;
		const std::wstring firstClsid = AsioRegistration::wrapperClsidFor(latin);
		const std::wstring secondName = AsioEntryWriter::writeEntry(registry, second, recordFor(second), L"C:\\eapo");
		harness.expect(registry.readValue(firstKey, L"CLSID") == firstClsid, "writing the second entry keeps the first one");
		harness.expect(secondName != firstName, "the second entry gets its own name");
		eapo::asio::WrapperRecord off = recordFor(second);
		off.options.processOutput = false;
		off.options.processInput = false;
		AsioEntryWriter::removeEntry(registry, second, off, L"C:\\eapo");
		harness.expect(registry.readValue(firstKey, L"CLSID") == firstClsid, "removing the second entry keeps the first one");
		harness.expect(AsioRegistration::registeredEntryName(registry, AsioRegistration::wrapperClsidFor(cyrillic)).empty(), "the second entry is gone");

		// The second entry again, then the first one goes: rewriting the
		// second (an option changed) keeps its number, so a DAW that saved
		// that name still finds it.
		const std::wstring numbered = AsioEntryWriter::writeEntry(registry, second, recordFor(second), L"C:\\eapo");
		eapo::asio::WrapperRecord firstOff = recordFor(first);
		firstOff.options.processOutput = false;
		firstOff.options.processInput = false;
		AsioEntryWriter::removeEntry(registry, first, firstOff, L"C:\\eapo");
		harness.expect(AsioEntryWriter::writeEntry(registry, second, recordFor(second), L"C:\\eapo") == numbered,
			"rewriting the numbered entry keeps its name");
		harness.expect(AsioRegistration::registeredEntryName(registry, AsioRegistration::wrapperClsidFor(cyrillic)) == numbered,
			"and the entry under it points at the second endpoint");
	}

	// #575: an entry an earlier version wrote under a Cyrillic name is an
	// upgrade the Device Selector applies on OK, which writes it again under
	// its ASCII name, keeping the record.
	TEST_CASE(DeviceRecordTests, testOldNonAsciiEntryNameIsAnUpgrade)
	{
		test::FakeRegistry registry;
		const std::wstring dac = L"{A6974EEF-CBB1-4E81-B9CA-34B91FFF5279}";
		const std::wstring dacKey = std::wstring(renderKeyPath) + L"\\" + dac;
		const std::wstring cyrillic = L"\u0414\u0438\u043d\u0430\u043c\u0438\u043a";
		registry.seedString(APP_REGPATH, L"InstallPath", installDirectory().path());
		registry.seedDword(dacKey, L"DeviceState", 1);
		registry.seedString(dacKey + L"\\Properties", connectionValueName, cyrillic);
		registry.seedString(dacKey + L"\\Properties", deviceValueName, L"Eitr 2");

		DeviceAPOInfo first(registry);
		harness.require(first.load(dac, toppingClsid), "the playback endpoint loads before its install");
		first.getSelectedInstallState().installPreMix = true;
		first.getSelectedInstallState().installPostMix = true;
		first.getSelectedInstallState().asioEntry = true;
		first.install();
		const std::wstring wrapper = AsioRegistration::wrapperClsidFor(dac);
		const std::wstring current = AsioRegistration::registeredEntryName(registry, wrapper);
		harness.require(!current.empty() && eapo::asio::drivername::isPrintableAscii(current), "the entry is written under an ASCII name");

		DeviceAPOInfo fresh(registry);
		harness.require(fresh.load(dac, toppingClsid), "the endpoint reloads");
		harness.expectFalse(fresh.canBeUpgraded(), "an ASCII entry is not an upgrade");

		// What v2.97.0 wrote: the same entry under the Cyrillic name.
		registry.deleteKey(AsioRegistration::asioRoot(false) + L"\\" + current);
		const std::wstring old = AsioRegistration::asioRoot(false) + L"\\Eitr 2 - " + cyrillic + L" (EQ APO XT)";
		registry.seedString(old, L"CLSID", wrapper);
		DeviceAPOInfo older(registry);
		harness.require(older.load(dac, toppingClsid), "the endpoint reloads with the old entry");
		harness.expect(older.canBeUpgraded(), "an entry with a non-ASCII name is an upgrade");
		harness.expect(planFor(true, deviceFactsOf(older)).action == DeviceAction::Reinstall, "the Device Selector's OK reinstalls it");
		older.reinstall();
		harness.expectFalse(registry.keyExists(old), "the old entry is gone");
		harness.expect(AsioRegistration::registeredEntryName(registry, wrapper) == current, "the entry is back under its ASCII name");
		DeviceAPOInfo after(registry);
		harness.require(after.load(dac, toppingClsid), "the endpoint reloads after the upgrade");
		harness.expectFalse(after.canBeUpgraded(), "and is no longer an upgrade");
	}

	TEST_CASE(DeviceRecordTests, testWasapiRecordAndEndpointTarget)
	{
		test::FakeRegistry registry;
		const std::wstring endpoint = L"{A6974EEF-CBB1-4E81-B9CA-34B91FFF5279}";
		const AsioTarget target = AsioRegistration::endpointTarget(endpoint, L"Speakers", L"TOPPING USB DAC");
		harness.expect(target.name == L"TOPPING USB DAC - Speakers", "the entry base name is device - connection");
		harness.expect(target.clsid == endpoint, "the target CLSID is the endpoint GUID");
		harness.expect(AsioRegistration::endpointTarget(endpoint, L"Line\\Out", L"").name == L"Line/Out", "a backslash cannot name a key and becomes a slash");
		harness.expect(AsioRegistration::endpointTarget(endpoint, L"", L"Only device").name == L"Only device", "a missing connection name leaves the device name alone");
		harness.expect(AsioRegistration::entryNameFor(target.name) == L"TOPPING USB DAC - Speakers (EQ APO XT)", "the entry carries the suffix");
		harness.expect(!AsioRegistration::wrapperClsidFor(endpoint).empty() && AsioRegistration::wrapperClsidFor(endpoint) != endpoint, "the wrapper CLSID derives from the endpoint GUID");

		eapo::asio::WrapperRecord record;
		record.wrapperClsid = AsioRegistration::wrapperClsidFor(endpoint);
		record.targetKind = eapo::asio::TargetKind::WasapiExclusive;
		record.targetClsid = endpoint;
		record.targetName = target.name;
		record.renderEndpoint = endpoint;
		record.options.processOutput = true;
		record.options.processInput = false;
		eapo::asio::WrapperRecords::write(registry, record);
		eapo::asio::WrapperRecord back;
		harness.require(eapo::asio::WrapperRecords::read(registry, record.wrapperClsid, back), "the record reads back");
		harness.expect(back.targetKind == eapo::asio::TargetKind::WasapiExclusive, "the kind survives");
		harness.expect(back.renderEndpoint == endpoint, "the playback endpoint survives");
		harness.expect(back.captureEndpoint.empty(), "no recording endpoint was recorded");
		harness.expect(back.targetClsid == endpoint && back.targetName == target.name, "CLSID and name survive");
		harness.expectEqual(registry.readDWORDValue(eapo::asio::WrapperRecords::recordKey(record.wrapperClsid), L"TargetKind"), 1ul, "TargetKind 1 is the WASAPI kind");

		// A record written before the kind existed.
		const std::wstring oldKey = eapo::asio::WrapperRecords::recordKey(L"{0BAD0BAD-0000-4000-8000-000000000001}");
		registry.seedString(oldKey, L"TargetClsid", L"{6D241B5E-CF73-4043-A85F-EF11D4670955}");
		eapo::asio::WrapperRecord old;
		harness.require(eapo::asio::WrapperRecords::read(registry, L"{0BAD0BAD-0000-4000-8000-000000000001}", old), "an old record reads");
		harness.expect(old.targetKind == eapo::asio::TargetKind::AsioDriver, "and is a driver record");
		harness.expect(old.renderEndpoint.empty() && old.captureEndpoint.empty(), "with no endpoints");
	}

	// Audit #348 TD-08: an endpoint entry is named after the device's
	// friendly name at install time. Removing it after the device was renamed
	// used to derive the new name, miss the old key, and leave the entry in
	// every DAW's list. Removal now follows the wrapper CLSID.
	TEST_CASE(DeviceRecordTests, testUnregisterFindsAnEntryUnderItsOldName)
	{
		test::FakeRegistry registry;
		const std::wstring endpoint = L"{A6974EEF-CBB1-4E81-B9CA-34B91FFF5279}";
		const AsioTarget installed = AsioRegistration::endpointTarget(endpoint, L"Speakers", L"TOPPING USB DAC");
		AsioRegistration::registerWrapper(registry, installed, L"C:\\eapo\\EqualizerAPOAsio.dll", L"C:\\eapo\\x86\\EqualizerAPOAsio.dll");
		harness.require(AsioRegistration::wrapperRegistered(registry, installed), "the entry is registered under the install-time name");

		// An unrelated driver entry must survive the sweep.
		registry.seedString(L"HKEY_LOCAL_MACHINE\\SOFTWARE\\ASIO\\Other Driver", L"CLSID", L"{11111111-2222-3333-4444-555555555555}");

		const AsioTarget renamed = AsioRegistration::endpointTarget(endpoint, L"Speakers", L"Desk DAC");
		AsioRegistration::unregisterWrapper(registry, renamed);

		const std::wstring wrapperClsid = AsioRegistration::wrapperClsidFor(endpoint);
		for (int view = 0; view < 2; view++)
		{
			const std::wstring root = AsioRegistration::asioRoot(view == 1);
			bool left = false;
			if (registry.keyExists(root))
				for (const std::wstring& name : registry.enumSubKeys(root))
				{
					const std::wstring key = root + L"\\" + name;
					if (registry.valueExists(key, L"CLSID") && _wcsicmp(registry.readValue(key, L"CLSID").c_str(), wrapperClsid.c_str()) == 0)
						left = true;
				}
			harness.expect(!left, view == 0 ? "no 64-bit ASIO entry points at the wrapper after removal under a new name"
				: "no 32-bit ASIO entry points at the wrapper after removal under a new name");
		}
		harness.expect(registry.keyExists(L"HKEY_LOCAL_MACHINE\\SOFTWARE\\ASIO\\Other Driver"), "another driver's entry is left alone");
	}

	// #575: the lookups by CLSID walk every entry; a broken one (a CLSID that
	// is not text) is passed over instead of ending the walk.
	TEST_CASE(DeviceRecordTests, testBrokenEntryDoesNotStopTheLookups)
	{
		test::FakeRegistry registry;
		seedTargets(registry);
		registry.seedDword(AsioRegistration::asioRoot(false) + L"\\Broken (EQ APO XT)", L"CLSID", 7);
		AsioTarget target;
		target.name = L"Topping USB Audio Device";
		target.clsid = toppingClsid;
		target.description = target.name;
		bool threw = false;
		try
		{
			harness.expectFalse(AsioRegistration::wrapperRegistered(registry, target), "no entry before the registration");
			AsioRegistration::registerWrapper(registry, target, L"C:\\eapo\\EqualizerAPOAsio.dll", L"");
			harness.expectTrue(AsioRegistration::wrapperRegistered(registry, target), "the entry is found past the broken one");
			AsioRegistration::unregisterWrapper(registry, target);
		}
		catch (const WideError&)
		{
			threw = true;
		}
		harness.expectFalse(threw, "the broken entry throws nothing");
		harness.expectTrue(registry.keyExists(AsioRegistration::asioRoot(false) + L"\\Broken (EQ APO XT)"), "and is left alone");
	}

	// #575: a driver entry numbered because an endpoint's entry had its name
	// keeps the number through a reinstall of its only direction, which
	// removes the entry before writing it again.
	TEST_CASE(DeviceRecordTests, testDriverEntryKeepsItsNumberThroughAReinstall)
	{
		test::FakeRegistry registry;
		seedTargets(registry);
		const std::wstring taken = AsioRegistration::asioRoot(false) + L"\\Topping USB Audio Device (EQ APO XT)";
		registry.seedString(taken, L"CLSID", L"{11111111-2222-4333-8444-555555555555}");
		std::vector<std::shared_ptr<AbstractAPOInfo>> playback;
		AsioAPOInfo::appendInfos(playback, false, registry);
		std::shared_ptr<AbstractAPOInfo> out;
		for (const std::shared_ptr<AbstractAPOInfo>& info : playback)
			if (info->getDeviceName() == L"Topping USB Audio Device")
				out = info;
		harness.require(out != nullptr, "the Topping record exists");
		out->install();
		const std::wstring wrapper = AsioRegistration::wrapperClsidFor(toppingClsid);
		const std::wstring numbered = AsioRegistration::registeredEntryName(registry, wrapper);
		harness.expect(numbered == L"Topping USB Audio Device 2 (EQ APO XT)", "the driver entry is numbered");
		registry.deleteKey(taken);
		AsioAPOInfo* asioOut = static_cast<AsioAPOInfo*>(out.get());
		auto selected = asioOut->getEntryOptions();
		selected.synchronous = true;
		asioOut->setEntryOptions(selected);
		asioOut->reinstall();
		harness.expect(AsioRegistration::registeredEntryName(registry, wrapper) == numbered, "the reinstall keeps the number");
		harness.expect(asioOut->getLastOperationReport().asioEntry == numbered, "and the report names it");
		out->uninstall();
	}

	TEST_CASE(DeviceRecordTests, testRecordsShareOneWrapperRecord)
	{
		test::FakeRegistry registry;
		seedTargets(registry);
		std::vector<std::shared_ptr<AbstractAPOInfo>> playback, capture;
		AsioAPOInfo::appendInfos(playback, false, registry);
		AsioAPOInfo::appendInfos(capture, true, registry);
		harness.requireEqual(playback.size(), static_cast<size_t>(2), "a playback record per target");
		harness.requireEqual(capture.size(), static_cast<size_t>(2), "a capture record per target");

		std::shared_ptr<AbstractAPOInfo> out, in;
		for (const std::shared_ptr<AbstractAPOInfo>& info : playback)
		{
			if (info->getDeviceName() == L"Topping USB Audio Device")
				out = info;
		}
		for (const std::shared_ptr<AbstractAPOInfo>& info : capture)
		{
			if (info->getDeviceName() == L"Topping USB Audio Device")
				in = info;
		}
		harness.require(out != nullptr && in != nullptr, "both Topping records exist");
		harness.expect(out->getConnectionName() == L"ASIO", "the connection name is ASIO");
		harness.expect(out->getDeviceGuid() == toppingClsid, "the device GUID is the target CLSID");
		harness.expect(out->getDeviceString() == std::wstring(L"ASIO Topping USB Audio Device ") + toppingClsid, "the Device: string is connection, name, CLSID");
		harness.expect(out->getTransportLabel() == L"ASIO", "the transport label is the one word");
		harness.expectFalse(out->isDefaultDevice(), "never the default device");
		harness.expectFalse(out->isInstalled(), "not installed before install()");
		harness.expectFalse(in->isInstalled(), "the capture record is not installed either");
		harness.expectEqual(out->getChannelCount(), 0u, "no facts: channel count unknown");
		harness.expectEqual(out->getChannelMask(), 0ul, "no facts: mask unknown");

		out->install();
		harness.expectTrue(out->isInstalled(), "the playback record is installed");
		harness.expectFalse(in->isInstalled(), "the capture record is untouched");
		const std::wstring wrapper = AsioRegistration::wrapperClsidFor(toppingClsid);
		eapo::asio::WrapperRecord record;
		harness.require(eapo::asio::WrapperRecords::read(registry, wrapper, record), "the wrapper record exists");
		harness.expectTrue(record.options.processOutput, "ProcessOutput is on");
		harness.expectFalse(record.options.processInput, "ProcessInput stays off");
		harness.expect(record.targetClsid == toppingClsid, "the record names the target");
		harness.expect(registry.readValue(AsioRegistration::classesClsidRoot(false) + L"\\" + wrapper + L"\\InprocServer32", L"")
			== installDirectory().path() + L"\\EqualizerAPOAsio.dll", "the class tree points at the install directory's DLL");
		harness.expectFalse(registry.keyExists(AsioRegistration::classesClsidRoot(true) + L"\\" + wrapper), "no 32-bit view when the x86 DLL file is absent");

		// A second enumeration sees the state.
		std::vector<std::shared_ptr<AbstractAPOInfo>> again;
		AsioAPOInfo::appendInfos(again, false, registry);
		bool seenInstalled = false;
		for (const std::shared_ptr<AbstractAPOInfo>& info : again)
			seenInstalled = seenInstalled || (info->getDeviceName() == L"Topping USB Audio Device" && info->isInstalled());
		harness.expect(seenInstalled, "a fresh record reads the installed state back");

		in->install();
		harness.require(eapo::asio::WrapperRecords::read(registry, wrapper, record), "the wrapper record still exists");
		harness.expectTrue(record.options.processInput && record.options.processOutput, "both directions on after the capture install");

		out->uninstall();
		harness.expectFalse(out->isInstalled(), "playback uninstalled");
		harness.require(eapo::asio::WrapperRecords::read(registry, wrapper, record), "the record stays while capture is on");
		harness.expectTrue(record.options.processInput, "capture still on");
		harness.expectTrue(AsioRegistration::wrapperRegistered(registry, static_cast<AsioAPOInfo*>(out.get())->getTarget()), "the entry stays while one direction is on");

		in->uninstall();
		harness.expectFalse(eapo::asio::WrapperRecords::read(registry, wrapper, record), "the record goes with the last direction");
		harness.expectFalse(AsioRegistration::wrapperRegistered(registry, static_cast<AsioAPOInfo*>(out.get())->getTarget()), "the entry goes with the last direction");

		out->reinstall();
		harness.expectTrue(out->isInstalled(), "reinstall installs");

		// The synchronous mode is the record's one option, shared by both directions.
		AsioAPOInfo* asioOut = static_cast<AsioAPOInfo*>(out.get());
		harness.expectFalse(asioOut->getEntryOptions().synchronous, "pipelined by default");
		harness.expectFalse(asioOut->hasChanges(), "no change before the option is touched");
		auto selected = asioOut->getEntryOptions();
		selected.synchronous = true;
		asioOut->setEntryOptions(selected);
		harness.expectTrue(asioOut->hasChanges(), "selecting the option is a change on an installed record");
		asioOut->reinstall();
		harness.require(eapo::asio::WrapperRecords::read(registry, wrapper, record), "the record survives the reinstall");
		harness.expect(record.options.mode == eapo::asio::Mode::Sync, "the record now runs synchronous");
		harness.expectFalse(asioOut->hasChanges(), "applied: no change pending");
		harness.expectTrue(asioOut->getEntryOptions().synchronous, "the option reads back");
		out->uninstall();
	}

	TEST_CASE(DeviceRecordTests, testBootAndHost32Options)
	{
		test::FakeRegistry registry;
		seedTargets(registry);
		std::vector<std::shared_ptr<AbstractAPOInfo>> playback;
		AsioAPOInfo::appendInfos(playback, false, registry);
		AsioAPOInfo* topping = nullptr;
		AsioAPOInfo* minidsp = nullptr;
		for (const std::shared_ptr<AbstractAPOInfo>& info : playback)
		{
			AsioAPOInfo* record = static_cast<AsioAPOInfo*>(info.get());
			if (record->getDeviceGuid() == toppingClsid)
				topping = record;
			else if (record->getDeviceGuid() == minidspClsid)
				minidsp = record;
		}
		harness.require(topping != nullptr && minidsp != nullptr, "both playback records exist");
		harness.expectFalse(topping->getEntryOptions().autoStart, "start at boot is off by default");
		harness.expectFalse(topping->getEntryOptions().host32, "32-bit host support is off by default");
		harness.expectEqual(topping->getEntryOptions().deadlinePercent, 25u, "the wait defaults to a quarter of the buffer");
		harness.expectFalse(topping->canHost32(), "no x86 wrapper file beside this test: 32-bit support unavailable");

		topping->install();
		harness.expectFalse(AsioRegistration::autoStartRegistered(registry), "installing without the option writes no Run value");
		auto selected = topping->getEntryOptions();
		selected.autoStart = true;
		topping->setEntryOptions(selected);
		harness.expectTrue(topping->hasChanges(), "turning the option on is a change on an installed record");
		topping->reinstall();
		harness.expectTrue(AsioRegistration::autoStartRegistered(registry), "the Run value appears");
		harness.expect(registry.readValue(AsioRegistration::autoStartKey(), AsioRegistration::autoStartValueName())
			== L"\"" + installDirectory().path() + L"\\EqualizerAPOHost.exe\" --resident", "the Run value starts the host resident");
		harness.expect(topping->getEntryOptions().autoStart && !topping->hasChanges(), "applied: the option reads back, no change pending");

		auto other = minidsp->getEntryOptions();
		other.autoStart = true;
		minidsp->setEntryOptions(other);
		minidsp->install();
		selected.autoStart = false;
		topping->setEntryOptions(selected);
		topping->reinstall();
		harness.expectTrue(AsioRegistration::autoStartRegistered(registry), "the value stays while another target asks for it");
		minidsp->uninstall();
		harness.expectFalse(AsioRegistration::autoStartRegistered(registry), "the last target's uninstall removes it");

		selected.deadlinePercent = 75;
		selected.host32 = true;
		topping->setEntryOptions(selected);
		harness.expectTrue(topping->hasChanges(), "the wait share and 32-bit support are changes too");
		topping->reinstall();
		eapo::asio::WrapperRecord record;
		harness.require(eapo::asio::WrapperRecords::read(registry, topping->getWrapperClsid(), record), "the record exists");
		harness.expectEqual(record.options.deadlinePercent, 75u, "the wait share is in the record");
		harness.expectTrue(record.register32, "32-bit support is in the record");
		harness.expectFalse(registry.keyExists(AsioRegistration::classesClsidRoot(true) + L"\\" + topping->getWrapperClsid()),
			"without the x86 file the 32-bit view still stays empty");
		harness.expectEqual(topping->getEntryOptions().deadlinePercent, 75u, "the wait share reads back");
		harness.expectFalse(topping->hasChanges(), "applied");

		// With the x86 wrapper in the install directory the same record
		// registers the 32-bit view.
		const std::wstring x86 = installDirectory().subdirectory(L"x86");
		const std::wstring wrapper32 = AsioRegistration::wrapper32DllPath(installDirectory().path());
		CloseHandle(CreateFileW(wrapper32.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
		harness.expectTrue(topping->canHost32(), "an x86 wrapper in the install directory makes 32-bit support available");
		topping->reinstall();
		harness.expect(registry.keyExists(AsioRegistration::classesClsidRoot(true) + L"\\" + topping->getWrapperClsid())
			&& registry.readValue(AsioRegistration::classesClsidRoot(true) + L"\\" + topping->getWrapperClsid() + L"\\InprocServer32", L"")
				== wrapper32, "and the 32-bit class tree points at it");
		DeleteFileW(wrapper32.c_str());
		RemoveDirectoryW(x86.c_str());
		topping->uninstall();
		harness.expectFalse(eapo::asio::WrapperRecords::read(registry, topping->getWrapperClsid(), record), "the record goes with the last direction");
	}

	TEST_CASE(DeviceRecordTests, testEveryEntryOptionRoundTripsAndApplyingOneChangesOnlyThatOption)
	{
		for (const eapo::asio::EntryOptionField& field : eapo::asio::entryOptionFields)
		{
			const uint32_t changedValue = field.defaultValue == 0 ? 1u : field.defaultValue + 50u;
			const std::string fieldName = field.memberName;

			test::FakeRegistry roundTripRegistry;
			eapo::asio::WrapperRecord record;
			record.wrapperClsid = AsioRegistration::wrapperClsidFor(toppingClsid);
			record.targetClsid = toppingClsid;
			eapo::asio::EntryOptions roundTripOptions;
			eapo::asio::setEntryOptionValue(roundTripOptions, field.id, changedValue);
			eapo::asio::WrapperRecords::setEntryOptions(record, roundTripOptions);
			eapo::asio::WrapperRecords::write(roundTripRegistry, record);
			eapo::asio::WrapperRecord roundTripRecord;
			harness.require(eapo::asio::WrapperRecords::read(roundTripRegistry, record.wrapperClsid, roundTripRecord),
				fieldName + " record reads back");
			const eapo::asio::EntryOptions roundTripResult = eapo::asio::WrapperRecords::entryOptions(roundTripRecord);
			harness.expectEqual(eapo::asio::entryOptionValue(roundTripResult, field.id), changedValue,
				fieldName + " survives a record write and read");

			test::FakeRegistry registry;
			seedTargets(registry);
			std::vector<std::shared_ptr<AbstractAPOInfo>> playback;
			std::vector<std::shared_ptr<AbstractAPOInfo>> capture;
			AsioAPOInfo::appendInfos(playback, false, registry);
			AsioAPOInfo::appendInfos(capture, true, registry);
			const auto findTarget = [](const std::vector<std::shared_ptr<AbstractAPOInfo>>& records) {
				for (const std::shared_ptr<AbstractAPOInfo>& info : records)
				{
					if (info->getDeviceGuid() == toppingClsid)
						return static_cast<AsioAPOInfo*>(info.get());
				}
				return static_cast<AsioAPOInfo*>(nullptr);
			};
			AsioAPOInfo* output = findTarget(playback);
			AsioAPOInfo* input = findTarget(capture);
			harness.require(output != nullptr && input != nullptr, fieldName + " has both target directions");

			eapo::asio::EntryOptions selected = output->getEntryOptions();
			eapo::asio::setEntryOptionValue(selected, field.id, changedValue);
			output->setEntryOptions(selected);
			output->install();
			harness.require(eapo::asio::WrapperRecords::read(registry, output->getWrapperClsid(), record),
				fieldName + " output install writes a wrapper record");
			eapo::asio::EntryOptions applied = eapo::asio::WrapperRecords::entryOptions(record);
			for (const eapo::asio::EntryOptionField& observed : eapo::asio::entryOptionFields)
			{
				const uint32_t expected = observed.id == field.id ? changedValue : observed.defaultValue;
				harness.expectEqual(eapo::asio::entryOptionValue(applied, observed.id), expected,
					fieldName + " apply leaves " + observed.memberName + " at the selected value");
			}

			// This input row was loaded before the output changed the shared option.
			// Its untouched false selection must not overwrite that change.
			input->install();
			harness.require(eapo::asio::WrapperRecords::read(registry, output->getWrapperClsid(), record),
				fieldName + " shared record survives the input install");
			applied = eapo::asio::WrapperRecords::entryOptions(record);
			for (const eapo::asio::EntryOptionField& observed : eapo::asio::entryOptionFields)
			{
				const uint32_t expected = observed.id == field.id ? changedValue : observed.defaultValue;
				harness.expectEqual(eapo::asio::entryOptionValue(applied, observed.id), expected,
					fieldName + " survives the untouched other direction's install for " + observed.memberName);
			}

			std::vector<std::shared_ptr<AbstractAPOInfo>> reloaded;
			AsioAPOInfo::appendInfos(reloaded, true, registry);
			AsioAPOInfo* reloadedInput = findTarget(reloaded);
			harness.require(reloadedInput != nullptr, fieldName + " input row reloads");
			harness.expectEqual(eapo::asio::entryOptionValue(reloadedInput->getEntryOptions(), field.id), changedValue,
				fieldName + " reads back into the input row");
			// The Device Selector's checkbox changes this one option. On its own it
			// has to be a pending change, or OK stays hidden and nothing is written.
			// A change to resampling alone must be a pending change.
			harness.expectFalse(reloadedInput->hasChanges(), fieldName + " reloaded row has nothing pending");
			eapo::asio::EntryOptions pending = reloadedInput->getEntryOptions();
			eapo::asio::setEntryOptionValue(pending, field.id, field.defaultValue);
			reloadedInput->setEntryOptions(pending);
			harness.expectTrue(reloadedInput->hasChanges(), fieldName + " alone is a pending change");
			eapo::asio::setEntryOptionValue(pending, field.id, changedValue);
			reloadedInput->setEntryOptions(pending);
			harness.expectFalse(reloadedInput->hasChanges(), fieldName + " restored leaves nothing pending");

			output->uninstall();
			input->uninstall();
		}
	}

	TEST_CASE(DeviceRecordTests, testAllowResamplingRoundTripAndLegacyRate)
	{
		test::FakeRegistry registry;
		eapo::asio::WrapperRecord record;
		record.wrapperClsid = AsioRegistration::wrapperClsidFor(toppingClsid);
		record.targetClsid = toppingClsid;
		const std::wstring key = eapo::asio::WrapperRecords::recordKey(record.wrapperClsid);
		for (const bool enabled : {false, true})
		{
			eapo::asio::EntryOptions options;
			options.allowResampling = enabled;
			eapo::asio::WrapperRecords::setEntryOptions(record, options);
			eapo::asio::WrapperRecords::write(registry, record);
			eapo::asio::WrapperRecord back;
			harness.require(eapo::asio::WrapperRecords::read(registry, record.wrapperClsid, back), "the resampling record reads back");
			harness.expectEqual(back.options.allowResampling, enabled, "the stream option round-trips");
			harness.expectEqual(eapo::asio::WrapperRecords::entryOptions(back).allowResampling, enabled, "the entry option round-trips");
			harness.expectEqual(registry.readDWORDValue(key, L"AllowResampling"), enabled ? 1ul : 0ul, "resampling is a boolean DWORD");
			harness.expectFalse(registry.valueExists(key, L"DeviceSampleRate"), "new writes never create the legacy rate value");
		}
		registry.deleteValue(key, L"AllowResampling");
		harness.require(eapo::asio::WrapperRecords::read(registry, record.wrapperClsid, record), "a record without either option reads");
		harness.expectFalse(record.options.allowResampling, "without either value resampling is off");
		registry.seedDword(key, L"DeviceSampleRate", 48000);
		harness.require(eapo::asio::WrapperRecords::read(registry, record.wrapperClsid, record), "a v2.87.0 record reads");
		harness.expectTrue(record.options.allowResampling, "a nonzero legacy rate enables resampling");
		registry.seedDword(key, L"AllowResampling", 0);
		harness.require(eapo::asio::WrapperRecords::read(registry, record.wrapperClsid, record), "an explicit off record reads");
		harness.expectFalse(record.options.allowResampling, "explicit off overrides a nonzero legacy rate");
		eapo::asio::WrapperRecords::write(registry, record);
		harness.expectEqual(registry.readDWORDValue(key, L"DeviceSampleRate"), 48000ul, "writes leave the obsolete value alone");
		registry.deleteValue(key, L"AllowResampling");
		registry.seedDword(key, L"DeviceSampleRate", 0);
		harness.require(eapo::asio::WrapperRecords::read(registry, record.wrapperClsid, record), "a disabled legacy record reads");
		harness.expectFalse(record.options.allowResampling, "a zero legacy rate keeps resampling off");
	}

	TEST_CASE(DeviceRecordTests, testReceiverOnlyAutoStart)
	{
		test::FakeRegistry registry;
		const std::wstring receiver = std::wstring(childApoPath) + L"\\" + toppingClsid;
		registry.seedString(receiver, receiveFromEndpointsValueName, L"true");
		registry.seedKey(std::wstring(renderKeyPath) + L"\\" + toppingClsid);
		refreshHostAutoStart(registry, L"C:\\eapo");
		harness.require(AsioRegistration::autoStartRegistered(registry), "a receiver alone writes the Run value");
		harness.expect(registry.readValue(AsioRegistration::autoStartKey(), AsioRegistration::autoStartValueName())
			== L"\"C:\\eapo\\EqualizerAPOHost.exe\" --resident", "the receiver starts the resident host at logon");
		refreshHostAutoStart(registry, L"");
		harness.expectTrue(AsioRegistration::autoStartRegistered(registry), "unknown install directory preserves a wanted Run value");
		registry.writeValue(receiver, receiveFromEndpointsValueName, L"false");
		refreshHostAutoStart(registry, L"");
		harness.expectFalse(AsioRegistration::autoStartRegistered(registry), "no wrapper and no receiver removes the Run value");

		eapo::asio::WrapperRecord wrapper;
		wrapper.wrapperClsid = AsioRegistration::wrapperClsidFor(minidspClsid);
		wrapper.targetClsid = minidspClsid;
		wrapper.options.processOutput = true;
		wrapper.autoStart = true;
		eapo::asio::WrapperRecords::write(registry, wrapper);
		registry.writeValue(receiver, receiveFromEndpointsValueName, L"true");
		refreshHostAutoStart(registry, L"C:\\eapo");
		registry.writeValue(receiver, receiveFromEndpointsValueName, L"false");
		refreshHostAutoStart(registry, L"C:\\eapo");
		harness.expectTrue(AsioRegistration::autoStartRegistered(registry), "a wrapper keeps autostart after the receiver is disabled");
		registry.writeValue(receiver, receiveFromEndpointsValueName, L"true");
		eapo::asio::WrapperRecords::remove(registry, wrapper.wrapperClsid);
		refreshHostAutoStart(registry, L"C:\\eapo");
		harness.expectTrue(AsioRegistration::autoStartRegistered(registry), "a receiver keeps autostart after the last wrapper is removed");
		registry.deleteValue(receiver, receiveFromEndpointsValueName);
		refreshHostAutoStart(registry, L"C:\\eapo");
		harness.expectFalse(AsioRegistration::autoStartRegistered(registry), "removing the last receiver option removes autostart");
	}

	TEST_CASE(DeviceRecordTests, testTailOnlyAutoStart)
	{
		test::FakeRegistry registry;
		const std::wstring tail = std::wstring(childApoPath) + L"\\" + toppingClsid;
		const std::wstring fx = std::wstring(renderKeyPath) + L"\\" + toppingClsid + L"\\FxProperties";
		registry.seedString(tail, allowSilentBufferValueName, L"true");
		registry.seedString(fx, efxGuidValueName, L"{EC1CC9CE-FAED-4822-828A-82A81A6F018F}");
		refreshHostAutoStart(registry, L"C:\\eapo");
		harness.require(AsioRegistration::autoStartRegistered(registry), "a tail endpoint alone writes the Run value");
		harness.expect(registry.readValue(AsioRegistration::autoStartKey(), AsioRegistration::autoStartValueName())
			== L"\"C:\\eapo\\EqualizerAPOHost.exe\" --resident", "the tail endpoint starts the resident host at logon");
		registry.writeValue(tail, allowSilentBufferValueName, L"false");
		refreshHostAutoStart(registry, L"C:\\eapo");
		harness.expectFalse(AsioRegistration::autoStartRegistered(registry),
			"turning off silent buffer modification removes the tail-only Run value");
	}

	TEST_CASE(DeviceRecordTests, testFactsFeedTheRecord)
	{
		test::FakeRegistry registry;
		seedTargets(registry);
		// What the engine host writes (EngineHostCore publishes through the
		// same function), read back by the records.
		eapo::asio::StreamFormat format;
		format.sampleRate = 96000.0;
		format.frames = 128;
		format.channels[0] = 2;
		format.channels[1] = 0;
		wcsncpy_s(format.deviceName, L"Topping USB Audio Device", _TRUNCATE);
		wcsncpy_s(format.deviceGuid, toppingClsid, _TRUNCATE);
		eapo::asio::StreamFacts::write(registry, format);
		const std::wstring facts = eapo::asio::StreamFacts::key(toppingClsid);
		harness.expect(facts == std::wstring(USER_REGPATH) + L"\\ASIO\\" + toppingClsid, "the facts live under the user's hive, keyed by the target CLSID");
		harness.expectEqual(registry.readDWORDValue(facts, L"Frames"), 128ul, "the buffer size is kept for diagnostics");
		harness.expect(registry.readValue(facts, L"DeviceName") == L"Topping USB Audio Device", "and so is the driver's name");
		std::vector<std::shared_ptr<AbstractAPOInfo>> playback, capture;
		AsioAPOInfo::appendInfos(playback, false, registry);
		AsioAPOInfo::appendInfos(capture, true, registry);
		std::shared_ptr<AbstractAPOInfo> out, in;
		for (const std::shared_ptr<AbstractAPOInfo>& info : playback)
		{
			if (info->getDeviceGuid() == toppingClsid)
				out = info;
		}
		for (const std::shared_ptr<AbstractAPOInfo>& info : capture)
		{
			if (info->getDeviceGuid() == toppingClsid)
				in = info;
		}
		harness.require(out != nullptr && in != nullptr, "records found");
		harness.expectEqual(out->getSampleRate(), 96000u, "the sample rate comes from the facts");
		harness.expectEqual(out->getChannelCount(), 2u, "the output channel count comes from the facts");
		harness.expectEqual(out->getChannelMask(), 3ul, "two channels derive the stereo mask");
		harness.expectEqual(in->getChannelCount(), 0u, "the capture record reads its own count");
		harness.expectEqual(in->getChannelMask(), 0ul, "and has no mask without channels");

		// The Editor names a wide interface's channels as the engine does (#696).
		format.channels[0] = 20;
		eapo::asio::StreamFacts::write(registry, format);
		const AsioAPOInfo wide(static_cast<AsioAPOInfo*>(out.get())->getTarget(), false, registry);
		harness.expectEqual(wide.getChannelMask(), static_cast<unsigned long>(
			eapo::asio::streamEngineSetup(format, eapo::asio::Direction::Output, L"").channelMask),
			"the record and the engine setup share one mask");
		harness.expect(wide.getChannelMask() != 0, "and twenty channels have one");

		eapo::asio::StreamShape shape;
		harness.expectFalse(eapo::asio::StreamFacts::read(registry, minidspClsid, shape), "a target never streamed has no facts");
		harness.expectEqual(shape.sampleRate, 0ul, "and reads as zero");
	}

	// Audit #348 TD-45: a target CLSID that is not a GUID derived an empty
	// wrapper CLSID, and registering it wrote the class values into the
	// CLSID root itself.
	TEST_CASE(DeviceRecordTests, testNonGuidTargetIsRefused)
	{
		test::FakeRegistry registry;
		seedTargets(registry);
		const std::wstring root = AsioRegistration::asioRoot(false);
		registry.seedKey(root + L"\\ProgID Driver");
		registry.seedString(root + L"\\ProgID Driver", L"CLSID", L"Vendor.AsioDriver");
		bool listed = false;
		for (const AsioTarget& target : AsioRegistration::enumerateTargets(registry))
			listed = listed || target.name == L"ProgID Driver";
		harness.expectFalse(listed, "a driver whose CLSID is not a GUID is not offered");

		AsioTarget target;
		target.name = L"ProgID Driver";
		target.clsid = L"Vendor.AsioDriver";
		target.description = target.name;
		bool refused = false;
		try
		{
			AsioRegistration::registerWrapper(registry, target, L"C:\\eapo\\EqualizerAPOAsio.dll", L"");
		}
		catch (const WideError&)
		{
			refused = true;
		}
		harness.expectTrue(refused, "registering it throws");
		harness.expectFalse(registry.keyExists(root + L"\\ProgID Driver (EQ APO XT)"), "and writes no entry");
		harness.expectFalse(registry.keyExists(AsioRegistration::classesClsidRoot(false)), "nor anything under the CLSID root");

		AsioRegistration::unregisterWrapper(registry, target);
		harness.expect(registry.keyExists(root + L"\\ProgID Driver"), "unregistering it touches nothing, the driver's own entry included");
	}

	AsioAPOInfo* findPlaybackRecord(const std::vector<std::shared_ptr<AbstractAPOInfo>>& list, const wchar_t* clsid)
	{
		for (const std::shared_ptr<AbstractAPOInfo>& info : list)
		{
			AsioAPOInfo* record = static_cast<AsioAPOInfo*>(info.get());
			if (record->getDeviceGuid() == clsid)
				return record;
		}
		return nullptr;
	}

	// Audit #348 C2/TD-31: the ASIO adapter wrote its record, the entry in
	// both views and the Run value straight to the registry, so a failure
	// midway left a record with no entry, and nothing was logged or
	// reported. The three operations now run in one transaction with a
	// report, like the endpoint adapter's.
	TEST_CASE(DeviceRecordTests, testOperationsAreTransactionalAndReported)
	{
		const std::wstring entryKey = AsioRegistration::asioRoot(false) + L"\\"
			+ AsioRegistration::entryNameFor(L"Topping USB Audio Device");
		const std::wstring recordKey = eapo::asio::WrapperRecords::recordKey(AsioRegistration::wrapperClsidFor(toppingClsid));

		{
			test::FakeRegistry registry;
			seedTargets(registry);
			std::vector<std::shared_ptr<AbstractAPOInfo>> playback;
			AsioAPOInfo::appendInfos(playback, false, registry);
			AsioAPOInfo* topping = findPlaybackRecord(playback, toppingClsid);
			harness.require(topping != nullptr, "the playback record exists");

			// The entry's Description is written after the record: failing it
			// stops the install midway.
			registry.failValueWrite(entryKey, L"Description");
			bool threw = false;
			try
			{
				topping->install();
			}
			catch (const WideError& e)
			{
				threw = true;
				harness.expectFalse(e.getMessage().empty(), "the failure carries a message");
			}
			harness.expectTrue(threw, "a failing install throws a WideError");
			harness.expectFalse(registry.keyExists(recordKey), "the record written before the failure is taken back");
			harness.expectFalse(registry.keyExists(entryKey), "no half-written entry is left");
			harness.expectFalse(topping->isInstalled(), "the record reads as not installed");
			const DeviceInstallReport& failed = topping->getLastOperationReport();
			harness.expect(failed.operation == DeviceInstallReport::Operation::Install, "the report names the install");
			harness.expect(failed.outcome == DeviceInstallReport::Outcome::Failed, "and says it failed");
			harness.expectFalse(failed.failure.empty(), "with the reason");
			harness.expectFalse(failed.leftInconsistent(), "and a complete rollback");
		}

		{
			test::FakeRegistry registry;
			seedTargets(registry);
			std::vector<std::shared_ptr<AbstractAPOInfo>> playback;
			AsioAPOInfo::appendInfos(playback, false, registry);
			AsioAPOInfo* topping = findPlaybackRecord(playback, toppingClsid);
			harness.require(topping != nullptr, "the playback record exists again");

			topping->install();
			const DeviceInstallReport& done = topping->getLastOperationReport();
			harness.expect(done.outcome == DeviceInstallReport::Outcome::Succeeded, "a clean install reports success");
			harness.expect(done.asioEntry == AsioRegistration::entryNameFor(L"Topping USB Audio Device"), "and names the entry");
			harness.expectFalse(done.appliedOperations.empty(), "and lists what it wrote");

			// A reinstall that fails in its install half must not leave the
			// entry removed by its uninstall half.
			auto selected = topping->getEntryOptions();
			selected.synchronous = true;
			topping->setEntryOptions(selected);
			registry.failValueWrite(recordKey, L"Mode");
			bool threw = false;
			try
			{
				topping->reinstall();
			}
			catch (const WideError&)
			{
				threw = true;
			}
			harness.expectTrue(threw, "the failing reinstall throws");
			harness.expectTrue(registry.keyExists(entryKey), "the entry is still registered");
			harness.expectTrue(registry.keyExists(recordKey), "and its record is back");
			harness.expectTrue(topping->isInstalled(), "the record still reads as installed");
			harness.expect(topping->getLastOperationReport().operation == DeviceInstallReport::Operation::Reinstall,
				"the report names the reinstall");
		}

		{
			// Without the InstallPath value there is no wrapper DLL to point
			// at. The endpoint adapter says so with a DeviceException, and so
			// does this one now (it used to surface readValue's RegistryError).
			test::FakeRegistry registry;
			seedTargets(registry);
			registry.deleteValue(APP_REGPATH, L"InstallPath");
			std::vector<std::shared_ptr<AbstractAPOInfo>> playback;
			AsioAPOInfo::appendInfos(playback, false, registry);
			AsioAPOInfo* topping = findPlaybackRecord(playback, toppingClsid);
			harness.require(topping != nullptr, "the playback record exists without InstallPath");
			harness.expectFalse(topping->canHost32(), "32-bit support reads as unavailable instead of throwing");
			bool deviceError = false;
			try
			{
				topping->install();
			}
			catch (const DeviceException&)
			{
				deviceError = true;
			}
			harness.expectTrue(deviceError, "a missing InstallPath is a DeviceException");
			harness.expectFalse(registry.keyExists(recordKey), "and nothing is written");
			harness.expectFalse(topping->changesNeedAudioRestart(), "an ASIO entry needs no audio service restart");
		}
	}
}

TEST_SUITE_CLEANUP(DeviceRecordTests, cleanupDeviceRecordTests)
{
	installDirectory().removeAll();
}
