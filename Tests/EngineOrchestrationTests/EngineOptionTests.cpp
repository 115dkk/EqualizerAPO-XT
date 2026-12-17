/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include "platform/windows/Win32Resource.h"
#include "runtime/lifetime/ScopeExit.h"
#include "services/registry/RegistryPaths.h"
#include "services/registry/RegistrySettings.h"
#include "services/windows/EngineOptionChange.h"
#include "Tests/FakeRegistry.h"
#include "../TestHarness.h"

namespace
{
using engineoptions::Option;
using test::FakeRegistry;

struct NamedOption
{
	Option option = Option::IgnoreConvolutionSilence;
	const wchar_t* name = L"";
};

std::vector<std::wstring> splitAfterProgramName(const std::wstring& arguments)
{
	std::vector<std::wstring> result;
	const std::wstring commandLine = L"program.exe " + arguments;
	int argc = 0;
	winutil::UniqueLocalPtr<wchar_t*> argv(CommandLineToArgvW(commandLine.c_str(), &argc));
	if (!argv)
		return result;
	for (int i = 1; i < argc; i++)
		result.push_back(argv.get()[i]);
	return result;
}

TEST_CASE(EngineOrchestrationTests, testOnlyNonemptyValuesOtherThanZeroDisableCpuOptions)
{
	constexpr wchar_t name[] = L"EAPO_XT_TEST_NO_CPU_OPTIONS";
	SCOPE_EXIT { SetEnvironmentVariableW(name, L"1"); };
	const auto disabled = [&](const wchar_t* value) {
		harness.require(SetEnvironmentVariableW(name, value) != FALSE, "the CPU option test switch changes");
		return engineoptions::cpuOptionsDisabledForTests();
	};
	harness.expectFalse(disabled(nullptr), "an unset switch leaves CPU options enabled");
	harness.expectFalse(disabled(L""), "an empty switch leaves CPU options enabled");
	harness.expectFalse(disabled(L"0"), "zero leaves CPU options enabled");
	harness.expectTrue(disabled(L"1"), "one disables CPU options");
	harness.expectTrue(disabled(L"00"), "only an exact zero is exempt");
	harness.expectTrue(disabled(L"false"), "other nonempty values disable CPU options");
}

TEST_CASE(EngineOrchestrationTests, testUnexpectedRegistryExceptionsKeepEachEngineOptionAtItsDefault)
{
	struct ThrowingRegistry final : FakeRegistry
	{
		std::wstring readValue(const std::wstring&, const std::wstring&) const override
		{
			throw std::runtime_error("unexpected read failure");
		}
	} registry;
	harness.expectTrue(readParallelConvolution(registry), "parallel convolution defaults to enabled");
	harness.expectTrue(readIgnoreConvolutionSilence(registry), "silence removal defaults to enabled");
	harness.expectTrue(readManageProcessorMinimum(registry), "processor floor defaults to enabled");
	harness.expectFalse(readEfficiencyCoreProcessing(registry), "efficiency-only placement defaults to disabled");
	harness.expectFalse(readReloadCrashedPlugins(registry), "a read failure disables processing fault retries");
}

TEST_CASE(EngineOrchestrationTests, testEngineOptionNamesAcceptOnlyExactPersistedNames)
{
	harness.expectTrue(std::wstring(engineoptions::valueName(Option::IgnoreConvolutionSilence))
		== L"IgnoreConvolutionSilence", "ignore-silence option uses the persisted value name");
	harness.expectTrue(std::wstring(engineoptions::valueName(Option::ParallelConvolution))
		== L"ParallelConvolution", "parallel option uses the persisted value name");
	harness.expectTrue(engineoptions::optionNamed(L"IgnoreConvolutionSilence")
		== Option::IgnoreConvolutionSilence, "the exact ignore-silence name maps back");
	harness.expectTrue(engineoptions::optionNamed(L"ParallelConvolution")
		== Option::ParallelConvolution, "the exact parallel name maps back");
	for (const std::wstring& rejected : {L"parallelconvolution", L"", L"EnableTrace"})
		harness.expectTrue(!engineoptions::optionNamed(rejected), "any other value name is rejected");
}

TEST_CASE(EngineOrchestrationTests, testEngineOptionReadDefaultsTrueAndWriteStoresExactText)
{
	for (const NamedOption& named : {
			NamedOption{Option::IgnoreConvolutionSilence, L"IgnoreConvolutionSilence"},
			NamedOption{Option::ParallelConvolution, L"ParallelConvolution"},
			NamedOption{Option::ManageProcessorMinimum, L"ManageProcessorMinimum"}})
	{
		harness.expectTrue(std::wstring(engineoptions::valueName(named.option)) == named.name,
			"the option uses the exact persisted name");
		harness.expectTrue(engineoptions::optionNamed(named.name) == named.option,
			"the persisted name maps back");
		FakeRegistry registry;
		registry.seedKey(APP_REGPATH);
		harness.expectTrue(engineoptions::read(registry, named.option), "an absent value defaults to true");
		registry.seedString(APP_REGPATH, named.name, L"False");
		harness.expectTrue(engineoptions::read(registry, named.option), "only exact lower-case false disables the option");
		registry.seedString(APP_REGPATH, named.name, L"false");
		harness.expectFalse(engineoptions::read(registry, named.option), "exact lower-case false disables the option");
		engineoptions::write(registry, named.option, false);
		harness.expectTrue(registry.readValue(APP_REGPATH, named.name) == L"false", "a disabled write stores exact lower-case false");
		engineoptions::write(registry, named.option, true);
		harness.expectTrue(registry.readValue(APP_REGPATH, named.name) == L"true", "an enabled write stores exact lower-case true");
	}
}

TEST_CASE(EngineOrchestrationTests, testOptInOptionsDefaultFalseAndNeedExactTrue)
{
	for (const NamedOption& named : {
			NamedOption{Option::EfficiencyCoreProcessing, L"EfficiencyCoreProcessing"},
			NamedOption{Option::ReloadCrashedPlugins, L"ReloadCrashedPlugins"}})
	{
		harness.expectTrue(std::wstring(engineoptions::valueName(named.option)) == named.name,
			"the option uses the exact persisted name");
		harness.expectTrue(engineoptions::optionNamed(named.name) == named.option,
			"the persisted option name maps back");
		FakeRegistry registry;
		harness.expectFalse(engineoptions::read(registry, named.option), "missing key defaults to false");
		registry.seedKey(APP_REGPATH);
		harness.expectFalse(engineoptions::read(registry, named.option), "missing value defaults to false");
		for (const wchar_t* value : {L"True", L"TRUE", L"1", L"false", L""})
		{
			registry.seedString(APP_REGPATH, named.name, value);
			harness.expectFalse(engineoptions::read(registry, named.option), "only exact true enables the option");
		}
		registry.seedDword(APP_REGPATH, named.name, 1);
		harness.expectFalse(engineoptions::read(registry, named.option), "wrong registry type defaults to false");
		for (bool enabled : {true, false})
		{
			engineoptions::write(registry, named.option, enabled);
			harness.expectEqual(engineoptions::read(registry, named.option), enabled, "opt-in option write/read round trip");
		}
		registry.denyRead(APP_REGPATH);
		harness.expectFalse(engineoptions::read(registry, named.option), "read error defaults to false");
	}
	harness.expectFalse(engineoptions::optionNamed(L"manageprocessorminimum").has_value(), "names are case sensitive");
}

TEST_CASE(EngineOrchestrationTests, testEngineOptionChildArgumentsRoundTripAllOptionsAndBothStates)
{
	for (const NamedOption& named : {
			NamedOption{Option::IgnoreConvolutionSilence, L"IgnoreConvolutionSilence"},
			NamedOption{Option::ParallelConvolution, L"ParallelConvolution"},
			NamedOption{Option::ManageProcessorMinimum, L"ManageProcessorMinimum"},
			NamedOption{Option::EfficiencyCoreProcessing, L"EfficiencyCoreProcessing"},
			NamedOption{Option::ReloadCrashedPlugins, L"ReloadCrashedPlugins"}})
	{
		for (const bool enabled : {false, true})
		{
			FakeRegistry registry;
			registry.seedKey(APP_REGPATH);
			const std::vector<std::wstring> arguments = splitAfterProgramName(
				engineoptions::setArguments(named.option, enabled));
			harness.requireEqual(arguments.size(), size_t(3), "the command line splits into the one-shot request shape");
			bool reported = false;
			const int result = engineoptions::applySetArguments(registry, arguments,
				[&](const std::wstring&) { reported = true; });
			harness.expectEqual(result, 0, "the child accepts a generated request");
			harness.expectFalse(reported, "a successful child reports no error");
			harness.expectTrue(registry.readValue(APP_REGPATH, named.name) == (enabled ? L"true" : L"false"),
				"the child stores the requested literal state");
		}
	}
}

TEST_CASE(EngineOrchestrationTests, testEngineOptionChildRejectsMalformedRequestsWithoutWriting)
{
	const std::vector<std::vector<std::wstring>> malformed = {
		{L"--other"},
		{L"ParallelConvolution"},
		{L"--eapo-set-engine-option", L"Unknown", L"false"},
		{L"--eapo-set-engine-option", L"ParallelConvolution", L"TRUE"},
		{L"--eapo-set-engine-option", L"ParallelConvolution", L"1"},
		{L"--eapo-set-engine-option", L"ParallelConvolution", L"false", L"extra"},
	};
	for (const std::vector<std::wstring>& arguments : malformed)
	{
		FakeRegistry registry;
		registry.seedString(APP_REGPATH, L"ParallelConvolution", L"true");
		unsigned reports = 0;
		harness.expectEqual(engineoptions::applySetArguments(registry, arguments,
			[&](const std::wstring&) { ++reports; }), 2, "a malformed one-shot request is rejected");
		harness.expectTrue(registry.readValue(APP_REGPATH, L"ParallelConvolution") == L"true",
			"a malformed request leaves the seeded value untouched");
		harness.expectEqual(reports, 0u, "shape errors do not report a registry failure");
	}
}

TEST_CASE(EngineOrchestrationTests, testEngineOptionChildReportsWriteFailureWithoutThrowing)
{
	FakeRegistry registry;
	registry.seedString(APP_REGPATH, L"ParallelConvolution", L"true");
	registry.failValueWrite(APP_REGPATH, L"ParallelConvolution");
	const std::vector<std::wstring> arguments = {
		L"--eapo-set-engine-option", L"ParallelConvolution", L"false"};
	unsigned reports = 0;
	std::wstring message;
	harness.expectEqual(engineoptions::applySetArguments(registry, arguments, [&](const std::wstring& error) {
		++reports;
		message = error;
	}), 1, "a failed registry write returns one");
	harness.expectEqual(reports, 1u, "a failed registry write calls the reporter once");
	harness.expectTrue(message == L"Error while writing registry value HKEY_LOCAL_MACHINE\\SOFTWARE\\EqualizerAPO\\ParallelConvolution: access is denied",
		"the reporter receives the registry error message");
	harness.expectEqual(engineoptions::applySetArguments(registry, arguments, [](const std::wstring&) {
		throw 7;
	}), 1, "a throwing reporter does not escape the one-shot child");
}

TEST_CASE(EngineOrchestrationTests, testEngineOptionRequestDistinguishesEveryLaunchAndExitOutcome)
{
	using engineoptions::SetRequest;
	unsigned waits = 0;
	std::optional<unsigned long> childExit = 0;
	const audioengine::WaitForExit wait = [&](HANDLE process, unsigned long timeout) {
		++waits;
		harness.expectTrue(process != nullptr, "wait receives the owned process handle");
		harness.expectEqual(timeout, 20000ul, "request forwards the 20 second deadline");
		return childExit;
	};
	const audioengine::ElevatedRun run = [&](const std::wstring& exe, const std::wstring& args) {
		harness.expectTrue(exe == L"test Editor.exe", "request launches the given executable");
		harness.expectTrue(args == L"--eapo-set-engine-option IgnoreConvolutionSilence false",
			"request launches with exactly the option name and literal state");
		winutil::ElevatedLaunch result;
		result.started = true;
		result.process.reset(CreateEventW(nullptr, TRUE, TRUE, nullptr));
		return result;
	};
	harness.expectTrue(engineoptions::requestSet(L"test Editor.exe", Option::IgnoreConvolutionSilence,
		false, run, wait, 20000) == SetRequest::Applied, "exit zero means applied");
	childExit = 3;
	harness.expectTrue(engineoptions::requestSet(L"test Editor.exe", Option::IgnoreConvolutionSilence,
		false, run, wait, 20000) == SetRequest::Failed, "a nonzero exit means failed");
	childExit.reset();
	harness.expectTrue(engineoptions::requestSet(L"test Editor.exe", Option::IgnoreConvolutionSilence,
		false, run, wait, 20000) == SetRequest::Failed, "a timeout or exit-query failure means failed");
	for (DWORD error : {DWORD(ERROR_CANCELLED), DWORD(ERROR_ACCESS_DENIED)})
	{
		const auto result = engineoptions::requestSet(L"test Editor.exe", Option::IgnoreConvolutionSilence, false,
			[error](const std::wstring&, const std::wstring&) {
				winutil::ElevatedLaunch launch;
				launch.error = error;
				return launch;
			}, wait, 20000);
		harness.expectTrue(result == (error == ERROR_CANCELLED ? SetRequest::Declined : SetRequest::Failed),
			"launch failures distinguish declined approval from other failures");
	}
	harness.expectTrue(engineoptions::requestSet(L"test Editor.exe", Option::IgnoreConvolutionSilence, false,
		[](const std::wstring&, const std::wstring&) {
			winutil::ElevatedLaunch result;
			result.started = true;
			return result;
		}, wait, 20000) == SetRequest::Failed, "a started launch without a process handle fails");
	harness.expectEqual(waits, 3u, "failed launches and a missing process handle are never waited on");
}
}
