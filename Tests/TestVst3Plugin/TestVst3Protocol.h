#pragma once

#include <cstdint>

namespace testvst3
{
// audit #566 TD-32: the fixture records calls, not the host's intended order.
struct PanelCalls
{
	unsigned sequence = 0;
	double sampleRate = 0.0;
	int blockFrames = 0;
};
using ReadPanelCalls = void (*)(PanelCalls*);
constexpr char panelCallsExport[] = "GetPanelCalls";

constexpr uint32_t stateMagic = 0x33545354u; // TST3

struct UiThreadCounters
{
	uint32_t liveComponents = 0;
	uint32_t boundThread = 0;
	uint32_t initializeViolations = 0;
	uint32_t terminateViolations = 0;
	uint32_t releaseViolations = 0;
	uint32_t attachViolations = 0;
};
using ReadUiThreadCounters = void (*)(UiThreadCounters*);
constexpr char uiThreadCountersExport[] = "GetUiThreadCounters";

// EAPO_TEST_VST3_PANEL=1 gives the editor a picture the panel tests can check:
// red, green after a left click that also edits the gain, and a blue popup
// window at the editor's right edge that a right click opens and another one
// closes. EAPO_TEST_VST3_PANEL=fault raises an access violation on the click;
// alpha paints the popup half transparent, premultiplied.
constexpr int panelPopupWidth = 100;
constexpr int panelPopupHeight = 60;

namespace mode
{
constexpr wchar_t panelOrder[] = L"PanelOrder.vst3";
constexpr wchar_t floatOnly[] = L"FloatOnly.vst3";
constexpr wchar_t rejectInit[] = L"RejectInit.vst3";
constexpr wchar_t rejectControllerCreation[] = L"RejectControllerCreation.vst3";
constexpr wchar_t rejectComponent[] = L"RejectComponent.vst3";
constexpr wchar_t rejectSecondInitialize[] = L"RejectSecondInitialize.vst3";
constexpr wchar_t throwSecondInitialize[] = L"ThrowSecondInitialize.vst3";
constexpr wchar_t controllerState[] = L"ControllerState.vst3";
constexpr wchar_t busInfoMismatch[] = L"BusInfoMismatch.vst3";
constexpr wchar_t upmixer[] = L"Upmixer.vst3";
constexpr wchar_t declaredUpmixer[] = L"DeclaredUpmixer.vst3";
// Takes every layout the upmixer takes, but comes up with 7.1 on both sides:
// a plug-in that can run stereo into 7.1 without being made for it.
constexpr wchar_t symmetricUpmixer[] = L"SymmetricUpmixer.vst3";
constexpr wchar_t rejectSetup[] = L"RejectSetup.vst3";
constexpr wchar_t rejectActive[] = L"RejectActive.vst3";
constexpr wchar_t rejectProcessing[] = L"RejectProcessing.vst3";
// setProcessing answers kNotImplemented, as the VST3 SDK's AudioEffect base
// class does, and still processes (LoudMax VST3 1.47, issue #478).
constexpr wchar_t unimplementedProcessing[] = L"UnimplementedProcessing.vst3";
constexpr wchar_t surround41CineOnly[] = L"Surround41CineOnly.vst3";
constexpr wchar_t surround41[] = L"Surround41.vst3";
constexpr wchar_t toneGenerator[] = L"ToneGenerator.vst3";
constexpr wchar_t latencyUpmixer[] = L"LatencyUpmixer.vst3";
constexpr wchar_t auxBusUpmixer[] = L"AuxBusUpmixer.vst3";
constexpr wchar_t retainHandler[] = L"RetainHandler.vst3";
constexpr wchar_t ignoreParameterFlush[] = L"IgnoreParameterFlush.vst3";
constexpr wchar_t faultProcess[] = L"FaultProcess.vst3";
constexpr wchar_t nanOutput[] = L"NanOutput.vst3";
constexpr wchar_t stateLatency[] = L"StateLatency.vst3";
constexpr wchar_t fpStateProcess[] = L"FpStateProcess.vst3";
constexpr wchar_t stackOverflowProcess[] = L"StackOverflowProcess.vst3";
constexpr wchar_t faultAllocation[] = L"FaultAllocation.vst3";
constexpr wchar_t faultCountClasses[] = L"FaultCountClasses.vst3";
constexpr wchar_t throwCountClasses[] = L"ThrowCountClasses.vst3";
constexpr wchar_t faultInitialize[] = L"FaultInitialize.vst3";
constexpr wchar_t faultControllerInitialize[] = L"FaultControllerInitialize.vst3";
constexpr wchar_t faultCreateInstance[] = L"FaultCreateInstance.vst3";
constexpr wchar_t faultInitDll[] = L"FaultInitDll.vst3";
constexpr wchar_t faultGetPluginFactory[] = L"FaultGetPluginFactory.vst3";
constexpr wchar_t faultNegotiation[] = L"FaultNegotiation.vst3";
constexpr wchar_t faultActive[] = L"FaultActive.vst3";
constexpr wchar_t faultDeactivate[] = L"FaultDeactivate.vst3";
constexpr wchar_t faultTerminate[] = L"FaultTerminate.vst3";
constexpr wchar_t faultRemoved[] = L"FaultRemoved.vst3";
constexpr wchar_t faultExitDll[] = L"FaultExitDll.vst3";
// The factory lists no class, so the host refuses the module after InitDll.
constexpr wchar_t noClassesFaultExitDll[] = L"NoClasses-FaultExitDll.vst3";
constexpr wchar_t faultPrepare[] = L"FaultPrepare.vst3";
constexpr wchar_t throwPrepare[] = L"ThrowPrepare.vst3";
constexpr wchar_t faultLatency[] = L"FaultLatency.vst3";
constexpr wchar_t faultState[] = L"FaultState.vst3";
constexpr wchar_t refuseState[] = L"RefuseState.vst3";
constexpr wchar_t fullName[] = L"FullName.vst3";
constexpr wchar_t spuriousDirty[] = L"SpuriousDirty.vst3";
constexpr wchar_t readOnlyMeter[] = L"ReadOnlyMeter.vst3";
constexpr wchar_t volatileState[] = L"VolatileState.vst3";
// getState raises three performEdit calls with the unchanged gain, as a
// JUCE-built upmixer does when it re-announces parameters from inside getState.
constexpr wchar_t editInGetState[] = L"EditInGetState.vst3";
}

#pragma pack(push, 1)
struct PluginState
{
	uint32_t magic = stateMagic;
	double gain = 1.0;
};
#pragma pack(pop)

constexpr wchar_t flushEnteredEvent[] = L"Local\\EqualizerAPO_XT_TestVst3_FlushEntered";
constexpr wchar_t flushContinueEvent[] = L"Local\\EqualizerAPO_XT_TestVst3_FlushContinue";
constexpr wchar_t concurrentProcessingEvent[] = L"Local\\EqualizerAPO_XT_TestVst3_ConcurrentProcessing";
constexpr wchar_t invalidTerminateEvent[] = L"Local\\EqualizerAPO_XT_TestVst3_InvalidTerminate";
}
