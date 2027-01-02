/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "EditorLogicTestSupport.h"
#include "Editor/vst/PluginLoadQueue.h"
#include "Editor/vst/VstPanelCall.h"
#include "Editor/widgets/cards/VSTPluginSession.h"
#include "vst/PanelOpening.h"
#include "../HybridConvTests/Vst3ModuleFault.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

TEST_CASE(EditorLogicTests, editorRetriesModuleRefusalsButNotModuleFaults)
{
	test::checkModuleQuarantine(harness, L"Editor-", [](const std::wstring& bundle) {
		const auto library = VSTPluginLibrary::getInstance(bundle);
		const auto refused = [](PluginLoadQueue::Result result) {
			expectFalse(AbstractLibrary::succeeded(result.status), "the module cannot be loaded");
		};
		// One attempt answers every row that waits for it.
		PluginLoadQueue::holdLoads();
		PluginLoadQueue::enqueue(library, {{}, {}}, refused);
		PluginLoadQueue::enqueue(library, {L"another state", {}}, refused);
		PluginLoadQueue::releaseLoads();
		requireTrue(PluginLoadQueue::waitForPendingLoads(20000), "the module request completed");
	});
}

TEST_CASE(EditorLogicTests, rebuildingRowsRetriesARefusedComponent)
{
	const auto bundle = test::prepareVst3Bundle(pathutil::exeDirectory(), L"TestVst3PluginModule.vst3",
		L"EditorRefused.vst3", testvst3::mode::rejectComponent);
	requireTrue(!bundle.empty(), "the refusal fixture is staged");
	const auto library = VSTPluginLibrary::getInstance(bundle);
	for (int i = 0; i < 2; ++i)
	{
		auto load = PluginLoadQueue::loadNow(library, {{}, {}});
		expectFalse(static_cast<bool>(load.createInstance(library)), "a refusal leaves the row unloaded");
		expectFalse(load.key.quarantined(), "a refusal does not quarantine the plug-in");
	}
	const auto attempts = reinterpret_cast<unsigned (*)()>(GetProcAddress(
		GetModuleHandleW(testvst3::mode::rejectComponent), "GetComponentInitializeCount"));
	requireTrue(attempts != nullptr, "the fixture counts component initializations");
	harness.expectEqual(attempts(), 2u, "the second row retries a refused initialization");
}

TEST_CASE(EditorLogicTests, aRefusedStateSurvivesPanelReadsUntilAnEdit)
{
	const auto bundle = test::prepareVst3Bundle(pathutil::exeDirectory(), L"TestVst3PluginModule.vst3",
		L"EditorRefusedState.vst3", testvst3::mode::refuseState);
	requireTrue(!bundle.empty(), "the state refusal fixture is staged");
	enum class Action { Accept, EditAndAccept, EmbedAndClose, ZoomAndAccept };
	for (bool vst3 : {false, true})
	{
		const auto library = VSTPluginLibrary::getInstance(vst3 ? bundle : pathutil::exeDirectory() + L"\\TestVst2Plugin.dll");
		const std::wstring saved = vst3 ? L"VFNUMwAAAAAAANA/" : L"!";
		const std::unordered_map<std::wstring, float> parameters{{L"Gain", 0.25f}};
		for (Action action : {Action::Accept, Action::EditAndAccept, Action::EmbedAndClose, Action::ZoomAndAccept})
		{
			if (action == Action::ZoomAndAccept && !vst3)
				continue;
			auto load = PluginLoadQueue::loadNow(library, {saved, parameters});
			auto effect = load.createInstance(library);
			requireTrue(effect != nullptr, "the plug-in loads before refusing the saved settings");
			auto chunk = saved;
			auto params = parameters;
			VSTPluginInstance::ProcessingLease lease;
			VstPanelReadback readback;
			const auto panel = vst::openPanel(*effect, {}, {
				[&] { return readback.restore(*effect, chunk, params); }, [] { return true; }}, lease);
			requireTrue(panel.ending == vst::PanelOpenResult::Ending::Opened, "a refusal still opens the panel");
			expectTrue(!panel.restored && readback.restoreRefused(), "the open panel reports refused settings");
			if (action == Action::EmbedAndClose)
				expectFalse(readback.readAndStore(*effect, chunk, params, false), "idle must not store rejected defaults");
			if (action == Action::EditAndAccept)
			{
				double actual = 0;
				std::wstring display;
				requireTrue(effect->setParameter(vst3 ? 100u : 0u, 0.375, actual, display) && actual == 0.375,
					"the panel changes the gain");
				expectTrue(readback.readAndStore(*effect, chunk, params, true) && !chunk.empty() && chunk != saved,
					"OK stores the new settings after an edit");
				expectFalse(readback.restoreRefused(), "storing an edit clears the refusal");
			}
			else if (action == Action::ZoomAndAccept)
			{
				// The editor's zoom is the controller's own: no parameter and no edit
				// call tells of it.
				winutil::UniqueWindowHandle parent(CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPED,
					0, 0, 640, 480, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr));
				short width = 0, height = 0;
				requireTrue(effect->startEditing(parent.get(), &width, &height), "the editor opens");
				SendMessageW(GetWindow(GetWindow(parent.get(), GW_CHILD), GW_CHILD), WM_APP + 78, 0, 0);
				expectTrue(readback.readAndStore(*effect, chunk, params, true) && chunk != saved,
					"OK stores a change that is not a parameter");
				effect->stopEditing();
			}
			else
				expectTrue(!readback.readAndStore(*effect, chunk, params, true) && chunk == saved && params == parameters,
					action == Action::Accept ? "OK must preserve refused settings" : "embedded close must preserve refused settings");
		}
	}
}

#ifndef __SANITIZE_ADDRESS__
TEST_CASE(EditorLogicTests, aPreviewLatencyFaultCannotEraseSavedStateOnIdleOrClose)
{
	const auto bundle = test::prepareVst3Bundle(pathutil::exeDirectory(), L"TestVst3PluginModule.vst3",
		L"EditorLatency.vst3", testvst3::mode::faultLatency);
	requireTrue(!bundle.empty(), "the latency fixture is staged");
	const auto library = VSTPluginLibrary::getInstance(bundle);
	const std::wstring saved = L"VFNUMwAAAAAAANA/"; // TST3, gain 0.25
	const std::unordered_map<std::wstring, float> parameters{{L"Gain", 0.25f}};
	auto load = PluginLoadQueue::loadNow(library, {saved, parameters});
	auto effect = load.createInstance(library);
	requireTrue(effect != nullptr, "the latency fixture initializes before restore");
	VSTPluginInstance::ProcessingLease lease;
	VstPanelReadback readback;
	const auto panel = vst::openPanel(*effect, {}, {
		[&] { return readback.restore(*effect, saved, parameters); }, [] { return true; }}, lease);
	requireTrue(panel.restored && panel.prepared && panel.ending == vst::PanelOpenResult::Ending::Opened,
		"the panel prepares and restores before preview attachment");
	VSTPluginInstance::NegotiationResult layout;
	requireTrue(!vstPanelFeedLayout(*effect, layout) && !effect->setupFault().result,
		"the preview latency query faults after restore");
	auto originalChunk = saved;
	auto originalParams = parameters;
	expectFalse(effect->readFromEffect(originalChunk, originalParams), "a detached instance reports read failure");
	expectTrue(originalChunk == saved && originalParams == parameters, "a failed read preserves caller buffers");
	for (bool close : {false, true})
	{
		auto chunk = saved;
		auto params = parameters;
		const bool stored = readback.readAndStore(*effect, chunk, params, close);
		expectFalse(stored && chunk.empty() && params.empty(), close
			? "close replaced saved settings with empty state" : "idle replaced saved settings with empty state");
		expectTrue(!stored && chunk == saved && params == parameters,
			"a failed preview leaves both the chunk and named parameters unchanged");
	}
	discardDetachedPanelInstance(effect, [&] { lease.reset(); });
	expectTrue(!effect && load.key.quarantined(), "the failed attachment unloads and quarantines the requested state");
	expectFalse(load.key.withState({L"", {}}).quarantined(), "the empty state was never requested");
}

TEST_CASE(EditorLogicTests, cardNegotiationUnloadsAFaultingInstanceButKeepsARefusal)
{
	for (const wchar_t* mode : {testvst3::mode::faultNegotiation, L"RefusedLayout.vst3"})
	{
		const bool fault = mode == testvst3::mode::faultNegotiation;
		const auto bundle = test::prepareVst3Bundle(pathutil::exeDirectory(), L"TestVst3PluginModule.vst3",
			(std::wstring(L"Card-") + mode).c_str(), mode);
		requireTrue(!bundle.empty(), "the negotiation fixture is staged");
		const auto library = VSTPluginLibrary::getInstance(bundle);
		auto load = PluginLoadQueue::loadNow(library, {L"original", {}});
		auto effect = load.createInstance(library);
		requireTrue(effect != nullptr, "the card initially loads the stereo instance");
		VSTBusFacts facts;
		facts.instanceLoaded = true;
		facts.isVST3 = true;
		facts.hasContract = true;
		facts.requestedInput = VST3BusLayout::Surround51;
		facts.requestedOutput = VST3BusLayout::Surround51;
		const VST3BusContract contract{facts.requestedInput, facts.requestedOutput};
		const auto requested = load.key.withState({L"edited", {{L"Gain", 0.5f}}});
		effect->setFaultKey(requested);
		negotiateVstCardBuses(effect.get(), facts, contract, {}, [&] {
			return discardDetachedPanelInstance(effect, [] {});
		});
		expectFalse(facts.accepted, "the stereo fixture cannot accept 5.1");
		expectFalse(load.key.quarantined(), "a previous state stays usable");
		if (fault)
		{
			expectTrue(!effect && !facts.instanceLoaded, "a negotiation fault unloads the card instance");
			expectTrue(requested.quarantined(), "the fault quarantines the current requested state");
			expectFalse(VSTBusVerdict::describe(facts).selectorsEnabled, "the fault leaves bus selectors disabled");
			auto retry = PluginLoadQueue::loadNow(library, {L"edited", {{L"Gain", 0.5f}}});
			expectFalse(static_cast<bool>(retry.createInstance(library)), "rebuilding cannot recreate the detached instance");
		}
		else
		{
			expectTrue(effect && !effect->detached() && facts.instanceLoaded && !requested.quarantined(),
				"a refused arrangement leaves the instance available");
			expectTrue(VSTBusVerdict::describe(facts).selectorsEnabled, "a refusal permits another layout");
		}
	}
}

TEST_CASE(EditorLogicTests, rebuildingRowsInitializesAFaultingPluginOnlyOncePerState)
{
	const auto bundle = test::prepareVst3Bundle(pathutil::exeDirectory(), L"TestVst3PluginModule.vst3",
		L"EditorAllocation.vst3", testvst3::mode::faultAllocation);
	requireTrue(!bundle.empty(), "the allocation fixture is staged");
	const auto library = VSTPluginLibrary::getInstance(bundle);
	const auto rebuild = [&](const std::wstring& chunk = L"saved") {
		PluginLoadQueue::enqueue(library, {chunk, {{L"Gain", 0.25f}}}, [library](PluginLoadQueue::Result result) {
			expectFalse(static_cast<bool>(result.createInstance(library)), "the faulting instance cannot initialize");
		});
	};
	PluginLoadQueue::holdLoads();
	rebuild();
	rebuild();
	PluginLoadQueue::releaseLoads();
	requireTrue(PluginLoadQueue::waitForPendingLoads(20000), "both rows received the shared load");
	const auto attempts = reinterpret_cast<int (*)()>(GetProcAddress(
		GetModuleHandleW(testvst3::mode::faultAllocation), "GetAllocationAttempts"));
	requireTrue(attempts != nullptr, "the fixture counts initialization attempts");
	expectEqual(attempts(), 1, "two rows sharing a load initialize the faulting instance once");
	for (int i = 0; i < 3; ++i)
	{
		rebuild();
		requireTrue(PluginLoadQueue::waitForPendingLoads(20000), "the rebuilt row received its result");
	}
	expectEqual(attempts(), 1, "rebuilding a row does not repeat the faulting allocation");
	const auto file = ConfigFileReference::library(L"", bundle, L"");
	expectTrue(vst::FaultKey(file.path, L"saved", {{L"Gain", 0.25f}}).quarantined(), "the engine sees the same fault");
	PluginLoadQueue::holdLoads();
	rebuild();
	rebuild(L"changed");
	PluginLoadQueue::releaseLoads();
	requireTrue(PluginLoadQueue::waitForPendingLoads(20000), "both states received their results");
	expectEqual(attempts(), 2, "only the changed chunk retries in a shared load");
	auto cached = PluginLoadQueue::loadNow(library, {L"saved", {{L"Gain", 0.25f}}});
	expectFalse(static_cast<bool>(cached.createInstance(library)), "the synchronous load also skips the fault");
	expectEqual(attempts(), 2, "the already loaded module does not bypass quarantine");
	auto changed = PluginLoadQueue::loadNow(library, {L"saved", {{L"Gain", 0.5f}}});
	expectFalse(static_cast<bool>(changed.createInstance(library)), "the changed parameters still fault");
	expectEqual(attempts(), 3, "changing just a parameter allows a retry");
}
#endif

TEST_CASE(EditorLogicTests, panelFaultsUnloadTheInstanceButAnEditorRefusalKeepsIt)
{
	for (const wchar_t* mode : {testvst3::mode::throwPrepare, L"RestoreThrows.vst3", L"EditorRefuses.vst3"})
	{
		const bool prepareFault = mode == testvst3::mode::throwPrepare;
		const bool restoreFault = std::wstring(mode) == L"RestoreThrows.vst3";
		const auto bundle = test::prepareVst3Bundle(pathutil::exeDirectory(), L"TestVst3PluginModule.vst3",
			(std::wstring(L"Panel-") + mode).c_str(), mode);
		requireTrue(!bundle.empty(), "the panel fixture is staged");
		const auto library = VSTPluginLibrary::getInstance(bundle);
		auto load = PluginLoadQueue::loadNow(library, {L"original", {}});
		auto effect = load.createInstance(library);
		requireTrue(effect != nullptr, "the row starts with a loaded instance");
		const auto panelKey = load.key.withState({L"edited", {{L"Gain", 0.5f}}});
		effect->setFaultKey(panelKey);
		VSTPluginInstance::ProcessingLease lease;
		bool editorCalled = false;
		const auto result = vst::openPanel(*effect, {}, {
			[&] {
				if (restoreFault)
					throw std::runtime_error("panel restore failed");
				return VSTPluginInstance::StateRestoreResult{};
			},
			[&] { editorCalled = true; return false; }}, lease);
		discardDetachedPanelInstance(effect, [&] { lease.reset(); });
		expectFalse(load.key.quarantined(), "the earlier state stays usable");
		if (prepareFault || restoreFault)
		{
			expectFalse(editorCalled || result.processing, "a fault precedes the editor and the processing lease");
			expectTrue(effect == nullptr, "a detached panel instance no longer counts as loaded");
			expectTrue(panelKey.quarantined(), "the row quarantines the state requested for this panel");
			auto retry = PluginLoadQueue::loadNow(library, {L"edited", {{L"Gain", 0.5f}}});
			expectFalse(static_cast<bool>(retry.createInstance(library)), "the next click cannot recreate the faulting instance");
			if (prepareFault)
			{
				const auto teardowns = reinterpret_cast<int (*)()>(GetProcAddress(GetModuleHandleW(mode), "GetFaultedTeardownCount"));
				requireTrue(teardowns != nullptr, "the fixture counts calls after a setup fault");
				expectEqual(teardowns(), 0, "discarding the wrapper does not terminate or release the faulted component");
			}
		}
		else
		{
			expectTrue(editorCalled && result.ending == vst::PanelOpenResult::Ending::EditorRefused,
				"an editor refusal remains distinguishable");
			expectTrue(effect != nullptr && !panelKey.quarantined(), "a refused editor keeps its usable instance");
		}
	}
}

TEST_CASE(EditorLogicTests, testPluginLoadsDeliverInOrderAndShutdownCancelsHeldRequests)
{
	// audit #669 TD-68: shutdown is terminal, so keep this queue's checks
	// together. Missing files exercise the real loader without running a DLL.
	using Result = AbstractLibrary::InitializeResult;
	QTemporaryDir directory;
	requireTrue(directory.isValid(), "the test owns an empty plug-in folder");
	const auto first = VSTPluginLibrary::getInstance(directory.filePath("first.dll").toStdWString());
	const auto second = VSTPluginLibrary::getInstance(directory.filePath("second.dll").toStdWString());
	QString order;
	bool onMain = true;
	bool missing = true;
	const auto record = [&](QChar tag) {
		return [&, tag](PluginLoadQueue::Result result) {
			onMain = onMain && QThread::isMainThread();
			missing = missing && result.status == Result::FileNotFound;
			order.append(tag);
		};
	};

	PluginLoadQueue::holdLoads();
	PluginLoadQueue::enqueue(first, {{}, {}}, record('A'));
	PluginLoadQueue::enqueue(second, {{}, {}}, record('B'));
	PluginLoadQueue::enqueue(first, {{}, {}}, record('C'));
	expectTrue(PluginLoadQueue::isPending(first.get()) && PluginLoadQueue::isPending(second.get()),
		"both libraries are pending while the loader is held");
	expectEqual(PluginLoadQueue::pendingCount(), 2, "two requests for the first library share one load");
	expectFalse(PluginLoadQueue::waitForPendingLoads(0), "a held queue cannot drain");
	expectTrue(order.isEmpty(), "the hold prevents early delivery");
	PluginLoadQueue::releaseLoads();
	const bool drained = PluginLoadQueue::waitForPendingLoads(20000);
	expectTrue(drained, "both loads deliver their results");
	expectEqual(order, QStringLiteral("ACB"), "one library's callbacks run in order before the next library's");
	expectTrue(onMain, "the loader delivers on the application thread");
	expectTrue(missing, "missing libraries report FileNotFound to each caller");
	expectEqual(PluginLoadQueue::pendingCount(), 0, "delivery drains the queue");

	PluginLoadQueue::holdLoads();
	PluginLoadQueue::enqueue(first, {{}, {}}, record('D'));
	expectTrue(PluginLoadQueue::shutdown(), "shutdown joins the held loader");
	expectFalse(PluginLoadQueue::isPending(first.get()), "shutdown drops the held request");
	QEventLoop wait;
	bool rejected = false;
	PluginLoadQueue::enqueue(second, {{}, {}}, [&](PluginLoadQueue::Result result) {
		rejected = result.status == Result::LoadingFailed && QThread::isMainThread();
		wait.quit();
	});
	QTimer::singleShot(20000, &wait, &QEventLoop::quit);
	wait.exec();
	expectTrue(rejected, "a request after shutdown receives LoadingFailed on the main thread");
	expectEqual(order, QStringLiteral("ACB"), "the cancelled library never delivers a callback");
}
