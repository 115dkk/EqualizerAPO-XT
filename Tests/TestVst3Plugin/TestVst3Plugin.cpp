/*
    A deterministic VST3 module used by the host integration tests. It requires
    the Windows module lifecycle entry point before exposing its factory, asks
    the host for the mandatory IMessage service during component initialization,
    processes stereo float/double audio, persists component state, and supplies
    a native HWND editor that requests a resize from its IPlugFrame.
*/

#define INIT_CLASS_IID
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <numbers>

#if defined(_M_ARM64)
#include <intrin.h>
#else
#include <immintrin.h>
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <mutex>
#include <stdexcept>

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstpluginterfacesupport.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/vstspeaker.h"
#include "TestVst3Protocol.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace
{
const TUID componentCid = INLINE_UID(0x7A53DB11, 0x446B41D4, 0x9D7659A1, 0x19A23401);
// The upmixer modes are another product: a name and an ID of its own. As with
// OpenSpatial Upmixer, the subcategory does not say what it is; the buses it
// comes up with do. The names are the wrong way round on purpose: only the one
// that is no upmixer (SymmetricUpmixer.vst3) is called one.
const TUID upmixerCid = INLINE_UID(0x5F1C7E02, 0x446B41D4, 0x9D7659A1, 0x19A23401);
const TUID controllerCid = INLINE_UID(0xC49B9B30, 0x72E44A1B, 0x935EAB31, 0x2EEFA402);
constexpr ParamID gainParamId = 100;
constexpr ParamID meterParamId = 101;

enum class ComponentScenario
{
	splitDouble,
	combinedDouble,
	splitFloat
};

bool moduleInitialized = false;
bool uiThreadBoundMode = false;
std::mutex uiThreadMutex;
testvst3::UiThreadCounters uiThreadCounters;
bool rejectComponentInitialize = false;
bool rejectControllerCreation = false;
bool rejectSecondInitialize = false;
bool throwSecondInitialize = false;
unsigned componentInitializeCount = 0;
bool componentStateUnavailable = false;
bool upmixerMode = false;
bool declaredUpmixerMode = false;
bool symmetricUpmixerMode = false;
bool panelOrderMode = false;
testvst3::PanelCalls panelCalls;
bool rejectSetupMode = false;
bool rejectActiveMode = false;
bool rejectProcessingMode = false;
bool unimplementedProcessingMode = false;
bool faultProcessMode = false;
bool nanOutputMode = false;
bool stateLatencyMode = false;
bool fpStateProcessMode = false;
bool stackOverflowProcessMode = false;
bool faultAllocationMode = false;
bool faultCountClassesMode = false;
bool throwCountClassesMode = false;
std::atomic<int> moduleInitAttempts{0};
std::atomic<int> allocationAttempts{0};
bool faultInitializeMode = false;
bool faultControllerInitializeMode = false;
bool faultCreateInstanceMode = false;
bool faultGetPluginFactoryMode = false;
bool faultNegotiationMode = false;
bool faultActiveMode = false;
bool faultDeactivateMode = false;
bool faultTerminateMode = false;
bool faultRemovedMode = false;
bool faultExitDllMode = false;
bool noClassesMode = false;
bool faultPrepareMode = false;
bool throwPrepareMode = false;
std::atomic<int> faultedTeardownCount{0};
// Set by the modes that die on the way out. Every later call into a component or
// an editor window of this module then counts in faultedTeardownCount.
std::atomic<bool> diedInTeardown{false};

void dieInTeardown()
{
	diedInTeardown = true;
	RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
}
bool faultLatencyMode = false;
bool faultStateMode = false;
bool refuseStateMode = false;
bool fullNameMode = false;
bool spuriousDirtyMode = false;
bool readOnlyMeterMode = false;
bool volatileStateMode = false;
bool editInGetStateMode = false;
bool floatOnlyMode = false;
bool surround41Mode = false;
bool surround41CineOnlyMode = false;
bool busInfoMismatchMode = false;
bool toneGeneratorMode = false;
bool latency512Mode = false;
bool retainHandlerMode = false;
bool hostContextNotImplementedMode = false;
// IgnoreParameterFlush.vst3 mode: like every DPF-based plug-in, a zero-sample
// process call returns before the parameter changes are read.
bool ignoreParameterFlushMode = false;
bool panelMode = false;
bool panelFaultMode = false;
bool panelAlphaMode = false;
// AuxBusUpmixer.vst3 mode: the upmixer with three mono auxiliary buses per
// direction beside its main pair, as zAuro Pro 2D-3D Upmixer 0.3.0 has. Like
// that plug-in it applies a setBusArrangements call that names the main buses
// alone and still answers kResultFalse; only a call naming all four buses of
// each direction is answered kResultOk.
bool auxBusMode = false;
std::atomic<int> auxBusPartialProposalCount{0};
std::atomic<int> upmixerComponentCount{0};
std::atomic<int> upmixerProcessCount{0};
std::atomic<unsigned long long> surround41AcceptedOutputArrangement{
	static_cast<unsigned long long>(SpeakerArr::kStereo)
};
std::atomic<bool> idleFlushInProgress{false};
// Every parameter change the processor received, over all process calls.
std::atomic<int> receivedParameterChangeCount{0};
std::atomic<int> editsRaisedInsideGetState{0};
std::atomic<int> processCallsInsideGetState{0};
std::atomic<unsigned long long> volatileStateReadCount{0};
std::atomic<int> readOnlyMeterAttachCount{0};
// RetainHandler.vst3 mode: the component handler kept past the host's
// setComponentHandler(nullptr), the way a misbehaving plug-in would.
IComponentHandler* retainedHandler = nullptr;
wchar_t loadedModulePath[MAX_PATH] = {};

void allocateAndFault(void*& allocation)
{
	++allocationAttempts;
	constexpr size_t bytes = 4 * 1024 * 1024;
	allocation = VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	if (!allocation)
		return;
	std::memset(allocation, 0x5a, bytes);
	RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
}

bool iidIs(const TUID iid, const FUID& expected)
{
	return FUnknownPrivate::iidEqual(iid, expected);
}

void copyTuid(TUID destination, const TUID source)
{
	std::memcpy(destination, source, sizeof(TUID));
}

void copyString128(String128 destination, const wchar_t* source)
{
	wcsncpy_s(reinterpret_cast<wchar_t*>(destination), 128, source, _TRUNCATE);
}

class RefCounted
{
protected:
	virtual ~RefCounted() = default;

	uint32 retain() { return ++refCount; }
	uint32 drop()
	{
		uint32 remaining = --refCount;
		if (remaining == 0)
			delete this;
		return remaining;
	}

private:
	std::atomic<uint32> refCount{1};
};

using testvst3::PluginState;

constexpr uint32 controllerStateMagic = 0x33554954; // TUI3

#pragma pack(push, 1)
struct ControllerPrivateState
{
	uint32 magic = controllerStateMagic;
	double zoom = 1.0;
};
#pragma pack(pop)

bool readState(IBStream* stream, PluginState& state)
{
	if (stream == nullptr)
		return false;
	int32 bytesRead = 0;
	PluginState incoming;
	if (stream->read(&incoming, sizeof(incoming), &bytesRead) != kResultOk
		|| bytesRead != sizeof(incoming) || incoming.magic != testvst3::stateMagic)
		return false;
	state = incoming;
	return true;
}

template<class State>
tresult writeState(IBStream* stream, const State& state)
{
	if (stream == nullptr)
		return kInvalidArgument;
	int32 bytesWritten = 0;
	return stream->write(const_cast<State*>(&state), sizeof(state), &bytesWritten) == kResultOk
		&& bytesWritten == sizeof(state) ? kResultOk : kResultFalse;
}

bool readControllerState(IBStream* stream, ControllerPrivateState& state)
{
	if (stream == nullptr)
		return false;
	int32 bytesRead = 0;
	ControllerPrivateState incoming;
	if (stream->read(&incoming, sizeof(incoming), &bytesRead) != kResultOk
		|| bytesRead != sizeof(incoming) || incoming.magic != controllerStateMagic)
		return false;
	state = incoming;
	return true;
}

void poisonFpControlState()
{
#if defined(_M_ARM64)
	constexpr unsigned __int64 roundTowardZero = 3ull << 22;
	constexpr unsigned __int64 inputDenormalAndDivideByZeroEnable = (1ull << 15) | (1ull << 9);
	unsigned __int64 state = static_cast<unsigned __int64>(_ReadStatusReg(ARM64_FPCR));
	state = (state & ~(3ull << 22)) | roundTowardZero | inputDenormalAndDivideByZeroEnable;
	_WriteStatusReg(ARM64_FPCR, static_cast<__int64>(state));
#else
	unsigned state = _mm_getcsr();
	state = (state & ~0x6000u) | 0x6000u;
	state &= ~0x0200u;
	_mm_setcsr(state);
#endif
}

volatile unsigned stackOverflowStop = 0;

__declspec(noinline) int overflowStack(unsigned depth)
{
	volatile unsigned char frame[4096];
	frame[0] = static_cast<unsigned char>(depth);
	frame[sizeof(frame) - 1] = static_cast<unsigned char>(depth >> 8);
	if (depth == stackOverflowStop)
		return frame[0] + frame[sizeof(frame) - 1];
	return frame[0] + frame[sizeof(frame) - 1] + overflowStack(depth + 1);
}

class TestView final : public IPlugView, public IPlugViewContentScaleSupport, private RefCounted
{
public:
	TestView(PluginState* state, IComponentHandler* handler, ControllerPrivateState* privateState,
		bool* privateStateDirty, ParamValue* meterValue)
		: state(state), handler(handler), privateState(privateState), privateStateDirty(privateStateDirty),
		meterValue(meterValue)
	{
		if (handler != nullptr)
			handler->addRef();
	}

	tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override
	{
		if (obj == nullptr)
			return kInvalidArgument;
		if (iidIs(iid, FUnknown::iid) || iidIs(iid, IPlugView::iid))
			*obj = static_cast<IPlugView*>(this);
		else if (iidIs(iid, IPlugViewContentScaleSupport::iid))
			*obj = static_cast<IPlugViewContentScaleSupport*>(this);
		else
		{
			*obj = nullptr;
			return kNoInterface;
		}
		addRef();
		return kResultOk;
	}
	uint32 PLUGIN_API addRef() override { return retain(); }
	uint32 PLUGIN_API release() override { return drop(); }

	tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override
	{
		return type != nullptr && std::strcmp(type, kPlatformTypeHWND) == 0 ? kResultOk : kResultFalse;
	}
	tresult PLUGIN_API attached(void* parent, FIDString type) override
	{
		if (uiThreadBoundMode)
		{
			std::lock_guard<std::mutex> lock(uiThreadMutex);
			if (uiThreadCounters.boundThread != GetCurrentThreadId())
			{
				++uiThreadCounters.attachViolations;
				return kResultFalse;
			}
		}
		if (isPlatformTypeSupported(type) != kResultOk || parent == nullptr)
			return kInvalidArgument;
		parentWindow = static_cast<HWND>(parent);
		wchar_t title[64];
		swprintf_s(title, L"TestVst3Plugin Gain %.2f Scale %.2f Zoom %.2f",
			state != nullptr ? state->gain : 1.0, contentScaleFactor,
			privateState != nullptr ? privateState->zoom : 1.0);
		window = CreateWindowExW(0, L"STATIC", title, WS_CHILD | WS_VISIBLE,
			0, 0, rect.getWidth(), rect.getHeight(), static_cast<HWND>(parent), nullptr, GetModuleHandleW(nullptr), nullptr);
		if (window == nullptr)
			return kResultFalse;
		SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
		originalWindowProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(window, GWLP_WNDPROC,
			reinterpret_cast<LONG_PTR>(&TestView::windowProc)));
		if (frame != nullptr)
		{
			ViewRect requested(0, 0, 360, 220);
			frame->resizeView(this, &requested);
		}
		if (handler != nullptr && readOnlyMeterMode && meterValue != nullptr)
		{
			*meterValue = (readOnlyMeterAttachCount.fetch_add(1) % 2) == 0 ? 0.25 : 0.75;
			handler->beginEdit(meterParamId);
			handler->performEdit(meterParamId, *meterValue);
			handler->endEdit(meterParamId);
		}
		if (handler != nullptr && spuriousDirtyMode)
		{
			IComponentHandler2* extendedHandler = nullptr;
			if (handler->queryInterface(IComponentHandler2::iid,
				reinterpret_cast<void**>(&extendedHandler)) == kResultOk && extendedHandler != nullptr)
			{
				extendedHandler->setDirty(true);
				extendedHandler->release();
			}
		}
		return kResultOk;
	}
	tresult PLUGIN_API removed() override
	{
		if (faultRemovedMode)
			dieInTeardown();
		if (popup != nullptr)
			DestroyWindow(popup);
		popup = nullptr;
		if (window != nullptr)
			DestroyWindow(window);
		window = nullptr;
		parentWindow = nullptr;
		return kResultOk;
	}
	tresult PLUGIN_API onWheel(float) override { return kResultFalse; }
	tresult PLUGIN_API onKeyDown(char16, int16, int16) override { return kResultFalse; }
	tresult PLUGIN_API onKeyUp(char16, int16, int16) override { return kResultFalse; }
	tresult PLUGIN_API getSize(ViewRect* size) override
	{
		if (size == nullptr)
			return kInvalidArgument;
		*size = rect;
		return kResultOk;
	}
	tresult PLUGIN_API onSize(ViewRect* newSize) override
	{
		if (newSize == nullptr)
			return kInvalidArgument;
		if (parentWindow != nullptr)
		{
			RECT parentRect = {};
			GetClientRect(parentWindow, &parentRect);
			if (parentRect.right - parentRect.left != newSize->getWidth()
				|| parentRect.bottom - parentRect.top != newSize->getHeight())
				return kResultFalse;
		}
		rect = *newSize;
		if (window != nullptr)
			SetWindowPos(window, nullptr, 0, 0, rect.getWidth(), rect.getHeight(), SWP_NOACTIVATE | SWP_NOZORDER);
		return kResultOk;
	}
	tresult PLUGIN_API onFocus(TBool) override { return kResultOk; }
	tresult PLUGIN_API setFrame(IPlugFrame* newFrame) override
	{
		if (frame != nullptr)
			frame->release();
		frame = newFrame;
		if (frame != nullptr)
			frame->addRef();
		return kResultOk;
	}
	tresult PLUGIN_API canResize() override { return kResultOk; }
	tresult PLUGIN_API checkSizeConstraint(ViewRect* size) override
	{
		if (size == nullptr)
			return kInvalidArgument;
		size->right = size->left + std::max<int32>(160, size->getWidth());
		size->bottom = size->top + std::max<int32>(90, size->getHeight());
		return kResultOk;
	}
	tresult PLUGIN_API setContentScaleFactor(ScaleFactor factor) override
	{
		contentScaleFactor = factor;
		if (window != nullptr)
		{
			wchar_t title[96];
			swprintf_s(title, L"TestVst3Plugin Gain %.2f Scale %.2f Zoom %.2f",
				state != nullptr ? state->gain : 1.0, contentScaleFactor,
				privateState != nullptr ? privateState->zoom : 1.0);
			SetWindowTextW(window, title);
		}
		return kResultOk;
	}

private:
	~TestView() override
	{
		removed();
		if (frame != nullptr)
			frame->release();
		if (handler != nullptr)
			handler->release();
	}

	static void paintSolid(HWND window, COLORREF color)
	{
		PAINTSTRUCT paint = {};
		const HDC dc = BeginPaint(window, &paint);
		RECT client = {};
		GetClientRect(window, &client);
		SetDCBrushColor(dc, color);
		FillRect(dc, &client, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
		EndPaint(window, &paint);
	}

	static void paintTranslucent(HWND window)
	{
		PAINTSTRUCT paint = {};
		const HDC dc = BeginPaint(window, &paint);
		const uint32 pixel = 0x80141464u;
		BITMAPINFO info = {};
		info.bmiHeader.biSize = sizeof(info.bmiHeader);
		info.bmiHeader.biWidth = 1;
		info.bmiHeader.biHeight = 1;
		info.bmiHeader.biPlanes = 1;
		info.bmiHeader.biBitCount = 32;
		StretchDIBits(dc, 0, 0, testvst3::panelPopupWidth, testvst3::panelPopupHeight,
			0, 0, 1, 1, &pixel, &info, DIB_RGB_COLORS, SRCCOPY);
		EndPaint(window, &paint);
	}

	static LRESULT CALLBACK popupProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
	{
		if (message == WM_PAINT)
		{
			if (panelAlphaMode)
				paintTranslucent(window);
			else
				paintSolid(window, RGB(40, 40, 200));
			return 0;
		}
		return DefWindowProcW(window, message, wParam, lParam);
	}

	void togglePopup()
	{
		if (popup != nullptr)
		{
			DestroyWindow(popup);
			popup = nullptr;
			return;
		}
		RECT area = {};
		GetWindowRect(window, &area);
		// Layered, because it is off screen in the tests: see OffscreenPanels in
		// HostPanelTests.cpp.
		popup = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED, L"STATIC", L"", WS_POPUP,
			area.right, area.top, testvst3::panelPopupWidth, testvst3::panelPopupHeight,
			GetAncestor(window, GA_ROOT), nullptr, GetModuleHandleW(nullptr), nullptr);
		if (popup == nullptr)
			return;
		SetWindowLongPtrW(popup, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&TestView::popupProc));
		SetLayeredWindowAttributes(popup, 0, 255, LWA_ALPHA);
		ShowWindow(popup, SW_SHOWNOACTIVATE);
	}

	// True when the message belongs to EAPO_TEST_VST3_PANEL and is done.
	bool handlePanelMessage(UINT message, LRESULT& result)
	{
		result = 0;
		switch (message)
		{
		case WM_NCHITTEST:
			// A STATIC control lets the pointer through otherwise.
			result = HTCLIENT;
			return true;
		case WM_ERASEBKGND:
			result = 1;
			return true;
		case WM_PAINT:
			paintSolid(window, clicked ? RGB(40, 200, 40) : RGB(200, 40, 40));
			return true;
		case WM_LBUTTONDOWN:
			if (panelFaultMode)
				RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
			clicked = true;
			InvalidateRect(window, nullptr, FALSE);
			if (state != nullptr)
				state->gain = 0.25;
			if (handler != nullptr)
			{
				handler->beginEdit(gainParamId);
				handler->performEdit(gainParamId, 0.25);
				handler->endEdit(gainParamId);
			}
			return true;
		case WM_RBUTTONDOWN:
			togglePopup();
			return true;
		default:
			return false;
		}
	}

	static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
	{
		if (diedInTeardown)
			++faultedTeardownCount;
		TestView* view = reinterpret_cast<TestView*>(GetWindowLongPtrW(window, GWLP_USERDATA));
		LRESULT panelResult = 0;
		if (view != nullptr && panelMode && view->handlePanelMessage(message, panelResult))
			return panelResult;
		if (view != nullptr && (message == WM_APP + 77 || message == WM_APP + 79))
		{
			if (view->handler != nullptr)
			{
				const ParamValue value = message == WM_APP + 79 ? 0.75 : 0.25;
				if (view->state != nullptr)
					view->state->gain = value;
				view->handler->beginEdit(gainParamId);
				view->handler->performEdit(gainParamId, value);
				view->handler->endEdit(gainParamId);
			}
			return 0;
		}
		if (view != nullptr && message == WM_APP + 78)
		{
			if (view->privateState != nullptr)
				view->privateState->zoom = 1.75;
			if (view->privateStateDirty != nullptr)
				*view->privateStateDirty = true;
			wchar_t title[96];
			swprintf_s(title, L"TestVst3Plugin Gain %.2f Scale %.2f Zoom %.2f",
				view->state != nullptr ? view->state->gain : 1.0,
				view->contentScaleFactor, view->privateState != nullptr ? view->privateState->zoom : 1.0);
			SetWindowTextW(window, title);
			if (view->handler != nullptr)
			{
				IComponentHandler2* extendedHandler = nullptr;
				if (view->handler->queryInterface(IComponentHandler2::iid,
					reinterpret_cast<void**>(&extendedHandler)) == kResultOk && extendedHandler != nullptr)
				{
					extendedHandler->setDirty(true);
					extendedHandler->release();
				}
			}
			return 0;
		}
		return view != nullptr && view->originalWindowProc != nullptr
			? CallWindowProcW(view->originalWindowProc, window, message, wParam, lParam)
			: DefWindowProcW(window, message, wParam, lParam);
	}

	ViewRect rect{0, 0, 320, 180};
	PluginState* state = nullptr;
	ScaleFactor contentScaleFactor = 1.0;
	IPlugFrame* frame = nullptr;
	IComponentHandler* handler = nullptr;
	ControllerPrivateState* privateState = nullptr;
	bool* privateStateDirty = nullptr;
	ParamValue* meterValue = nullptr;
	HWND parentWindow = nullptr;
	HWND window = nullptr;
	HWND popup = nullptr;
	bool clicked = false;
	WNDPROC originalWindowProc = nullptr;
};

IEditController* createTestController();

class TestComponent final : public IComponent, public IAudioProcessor, public IEditController, private RefCounted
{
public:
	TestComponent(ComponentScenario scenario)
		: combinedController(scenario == ComponentScenario::combinedDouble),
		supportsDouble(scenario != ComponentScenario::splitFloat)
	{
		if (uiThreadBoundMode)
		{
			std::lock_guard<std::mutex> lock(uiThreadMutex);
			uiThreadFirst = uiThreadCounters.liveComponents++ == 0;
			uiThreadCounted = true;
		}
		if (combinedController)
			controllerDelegate = createTestController();
	}

	tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override
	{
		if (obj == nullptr)
			return kInvalidArgument;
		if (iidIs(iid, FUnknown::iid) || iidIs(iid, IPluginBase::iid) || iidIs(iid, IComponent::iid))
			*obj = static_cast<IComponent*>(this);
		else if (iidIs(iid, IAudioProcessor::iid))
			*obj = static_cast<IAudioProcessor*>(this);
		else if (combinedController && iidIs(iid, IEditController::iid))
			*obj = static_cast<IEditController*>(this);
		else
		{
			*obj = nullptr;
			return kNoInterface;
		}
		addRef();
		return kResultOk;
	}
	uint32 PLUGIN_API addRef() override { return retain(); }
	uint32 PLUGIN_API release() override
	{
		if (faulted || diedInTeardown)
			++faultedTeardownCount;
		return drop();
	}

	tresult PLUGIN_API initialize(FUnknown* context) override
	{
		if (uiThreadBoundMode)
		{
			std::lock_guard<std::mutex> lock(uiThreadMutex);
			if (uiThreadFirst && uiThreadCounters.boundThread == 0)
				uiThreadCounters.boundThread = GetCurrentThreadId();
			if (uiThreadCounters.boundThread != 0 && uiThreadCounters.boundThread != GetCurrentThreadId())
				++uiThreadCounters.initializeViolations;
		}
		if (faultAllocationMode)
		{
			allocateAndFault(allocation);
			return kOutOfMemory;
		}
		if (faultInitializeMode)
			RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
		const unsigned initializeNumber = ++componentInitializeCount;
		if (initializeNumber == 2 && throwSecondInitialize)
			throw std::runtime_error("second component refused initialization");
		if (initializeNumber == 2 && rejectSecondInitialize)
			return kResultFalse;
		if (rejectComponentInitialize)
			return kResultFalse;
		if (context == nullptr)
			return kResultFalse;
		if (initialized)
		{
			doubleInitialized = true;
			return kResultFalse;
		}
		IHostApplication* host = nullptr;
		if (context->queryInterface(IHostApplication::iid, reinterpret_cast<void**>(&host)) != kResultOk || host == nullptr)
			return kResultFalse;
		TUID messageIid;
		IMessage::iid.toTUID(messageIid);
		IMessage* message = nullptr;
		tresult result = host->createInstance(messageIid, messageIid, reinterpret_cast<void**>(&message));
		host->release();
		if (result != kResultOk || message == nullptr || message->getAttributes() == nullptr)
		{
			if (message != nullptr)
				message->release();
			return kResultFalse;
		}
		message->setMessageID("host-contract");
		message->getAttributes()->setInt("ready", 1);
		message->release();
		if (combinedController && controllerDelegate->initialize(context) != kResultOk)
			return kResultFalse;
		initialized = true;
		return kResultOk;
	}
	tresult PLUGIN_API terminate() override
	{
		if (faulted || diedInTeardown)
			++faultedTeardownCount;
		if (faultTerminateMode)
			dieInTeardown();
		if (uiThreadCounted)
		{
			std::lock_guard<std::mutex> lock(uiThreadMutex);
			if (uiThreadCounters.boundThread != 0 && uiThreadCounters.boundThread != GetCurrentThreadId())
				++uiThreadCounters.terminateViolations;
		}
		if (!initialized)
		{
			HANDLE violation = OpenEventW(EVENT_MODIFY_STATE, FALSE, testvst3::invalidTerminateEvent);
			if (violation != nullptr)
			{
				SetEvent(violation);
				CloseHandle(violation);
			}
		}
		if (combinedController && initialized)
			controllerDelegate->terminate();
		initialized = false;
		return kResultOk;
	}
	tresult PLUGIN_API getControllerClassId(TUID classId) override
	{
		if (combinedController)
			return kNoInterface;
		copyTuid(classId, controllerCid);
		return kResultOk;
	}
	tresult PLUGIN_API setIoMode(IoMode) override { return kResultOk; }
	int32 PLUGIN_API getBusCount(MediaType type, BusDirection) override { return type == kAudio ? 1 : 0; }
	tresult PLUGIN_API getBusInfo(MediaType type, BusDirection direction, int32 index, BusInfo& info) override
	{
		if (type != kAudio || index != 0)
			return kInvalidArgument;
		std::memset(&info, 0, sizeof(info));
		info.mediaType = kAudio;
		info.direction = direction;
		info.channelCount = 2;
		info.busType = kMain;
		info.flags = BusInfo::kDefaultActive;
		copyString128(info.name, direction == kInput ? L"Stereo In" : L"Stereo Out");
		return kResultOk;
	}
	tresult PLUGIN_API getRoutingInfo(RoutingInfo&, RoutingInfo&) override { return kNotImplemented; }
	tresult PLUGIN_API activateBus(MediaType type, BusDirection, int32 index, TBool) override
	{
		return type == kAudio && index == 0 ? kResultOk : kInvalidArgument;
	}
	tresult PLUGIN_API setActive(TBool state) override
	{
		if (diedInTeardown)
			++faultedTeardownCount;
		if (!state && faultDeactivateMode)
			dieInTeardown();
		if (state && faultActiveMode)
			RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
		if (state && rejectActiveMode)
			return kResultFalse;
		active.store(state != 0);
		return kResultOk;
	}
	tresult PLUGIN_API setState(IBStream* stream) override
	{
		if (faultStateMode)
			RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
		if (refuseStateMode)
			return kResultFalse;
		if (panelOrderMode)
			panelCalls.sequence = panelCalls.sequence * 10 + 2;
		const bool restored = readState(stream, state);
		if (restored)
			stateRestored = true;
		return restored ? kResultOk : kResultFalse;
	}
	tresult PLUGIN_API getState(IBStream* stream) override
	{
		struct StateReadScope
		{
			StateReadScope(std::atomic<int>& depth) : depth(depth) { ++depth; }
			~StateReadScope() { --depth; }
			std::atomic<int>& depth;
		} readScope(getStateDepth);
		if (editInGetStateMode && componentHandler != nullptr)
		{
			for (int edit = 0; edit < 3; ++edit)
			{
				++editsRaisedInsideGetState;
				componentHandler->performEdit(gainParamId, getParamNormalized(gainParamId));
			}
		}
		if (componentStateUnavailable)
			return kNotImplemented;
		if (volatileStateMode || spuriousDirtyMode)
		{
			char data[sizeof(PluginState) + sizeof(unsigned long long)] = {};
			const unsigned long long readSerial = ++volatileStateReadCount;
			std::memcpy(data, &state, sizeof(state));
			std::memcpy(data + sizeof(state), &readSerial, sizeof(readSerial));
			int32 bytesWritten = 0;
			const int32 byteCount = static_cast<int32>(sizeof(data));
			return stream != nullptr && stream->write(data, byteCount, &bytesWritten) == kResultOk
				&& bytesWritten == byteCount ? kResultOk : kResultFalse;
		}
		return writeState(stream, state);
	}

	tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
		SpeakerArrangement* outputs, int32 numOuts) override
	{
		if (faultNegotiationMode && proposedLayout)
			RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
		proposedLayout = true;
		return numIns == 1 && numOuts == 1 && inputs != nullptr && outputs != nullptr
			&& inputs[0] == SpeakerArr::kStereo && outputs[0] == SpeakerArr::kStereo ? kResultOk : kResultFalse;
	}
	tresult PLUGIN_API getBusArrangement(BusDirection, int32 index, SpeakerArrangement& arrangement) override
	{
		if (index != 0)
			return kInvalidArgument;
		arrangement = SpeakerArr::kStereo;
		return kResultOk;
	}
	tresult PLUGIN_API canProcessSampleSize(int32 size) override
	{
		return size == kSample32 || (supportsDouble && size == kSample64) ? kResultOk : kResultFalse;
	}
	uint32 PLUGIN_API getLatencySamples() override
	{
		if (faultLatencyMode && stateRestored)
			RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
		return stateLatencyMode && stateRestored ? 64 : 0;
	}
	tresult PLUGIN_API setupProcessing(ProcessSetup& newSetup) override
	{
		if (throwPrepareMode || faultPrepareMode)
		{
			faulted = true;
			if (faultPrepareMode)
				RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
			throw std::runtime_error("fault during setupProcessing");
		}
		if (rejectSetupMode)
			return kResultFalse;
		setup = newSetup;
		if (panelOrderMode)
		{
			panelCalls.sampleRate = newSetup.sampleRate;
			panelCalls.blockFrames = newSetup.maxSamplesPerBlock;
			panelCalls.sequence = panelCalls.sequence * 10 + 1;
		}
		return kResultOk;
	}
	tresult PLUGIN_API setProcessing(TBool state) override
	{
		if (state && panelOrderMode)
			panelCalls.sequence = panelCalls.sequence * 10 + 3;
		if (state && rejectProcessingMode)
			return kResultFalse;
		if (state != 0 && idleFlushInProgress.load())
		{
			HANDLE violation = OpenEventW(EVENT_MODIFY_STATE, FALSE, testvst3::concurrentProcessingEvent);
			if (violation != nullptr)
			{
				SetEvent(violation);
				CloseHandle(violation);
			}
		}
		processing.store(state != 0);
		if (unimplementedProcessingMode)
			return kNotImplemented;
		return active.load() ? kResultOk : kResultFalse;
	}
	tresult PLUGIN_API process(ProcessData& data) override
	{
		if (editInGetStateMode && getStateDepth.load() != 0)
			++processCallsInsideGetState;
		if (faultProcessMode)
		{
			faulted = true;
			RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
		}
		if (fpStateProcessMode)
		{
			poisonFpControlState();
			return kResultOk;
		}
		if (stackOverflowProcessMode)
		{
			overflowStack(1);
			return kResultFalse;
		}
		if (!processing.load() || data.symbolicSampleSize != setup.symbolicSampleSize)
			return kResultFalse;
		if (ignoreParameterFlushMode && data.numSamples == 0)
			return kResultOk;
		if (readOnlyMeterMode && data.outputParameterChanges != nullptr)
		{
			int32 parameterIndex = 0;
			IParamValueQueue* meter = data.outputParameterChanges->addParameterData(meterParamId, parameterIndex);
			if (meter != nullptr)
			{
				int32 pointIndex = 0;
				meter->addPoint(0, 0.5, pointIndex);
			}
		}
		if (data.inputParameterChanges != nullptr)
		{
			for (int32 parameterIndex = 0; parameterIndex < data.inputParameterChanges->getParameterCount(); ++parameterIndex)
			{
				IParamValueQueue* queue = data.inputParameterChanges->getParameterData(parameterIndex);
				if (queue != nullptr && queue->getPointCount() > 0)
					++receivedParameterChangeCount;
				if (queue == nullptr || queue->getParameterId() != gainParamId || queue->getPointCount() == 0)
					continue;
				int32 sampleOffset = 0;
				ParamValue value = state.gain;
				if (queue->getPoint(queue->getPointCount() - 1, sampleOffset, value) == kResultOk)
					state.gain = value;
			}
		}
		// The host's idle parameter flush is the one process call without a
		// process context; the serialization test holds it here.
		if (data.processContext == nullptr)
		{
			HANDLE entered = OpenEventW(EVENT_MODIFY_STATE, FALSE, testvst3::flushEnteredEvent);
			HANDLE proceed = OpenEventW(SYNCHRONIZE, FALSE, testvst3::flushContinueEvent);
			if (entered != nullptr && proceed != nullptr)
			{
				idleFlushInProgress.store(true);
				SetEvent(entered);
				WaitForSingleObject(proceed, 5000);
				idleFlushInProgress.store(false);
			}
			if (entered != nullptr)
				CloseHandle(entered);
			if (proceed != nullptr)
				CloseHandle(proceed);
		}
		if (data.numSamples == 0 && data.numInputs == 0 && data.numOutputs == 0)
			return kResultOk;
		if (data.numInputs != 1 || data.numOutputs != 1 || data.inputs == nullptr || data.outputs == nullptr)
			return kResultFalse;
		if (toneGeneratorMode)
		{
			// ToneGenerator.vst3 mode: ignore the input and synthesize a tone
			// whose amplitude follows the gain parameter - the deterministic
			// stand-in for a plugin that plays its own calibration signal
			// (the panel monitor's fixture). -26 dBFS: comfortably above the
			// probe's audibility bar, gentle on a developer's speakers.
			for (int32 sample = 0; sample < data.numSamples; ++sample)
			{
				const double value = state.gain * 0.05 * std::sin(
					2.0 * std::numbers::pi_v<double> * 440.0
					* static_cast<double>(tonePosition + sample) / setup.sampleRate);
				for (int32 channel = 0; channel < 2; ++channel)
				{
					if (data.symbolicSampleSize == kSample64)
						data.outputs[0].channelBuffers64[channel][sample] = value;
					else
						data.outputs[0].channelBuffers32[channel][sample] = static_cast<float>(value);
				}
			}
			tonePosition += data.numSamples;
			return kResultOk;
		}
		for (int32 channel = 0; channel < 2; ++channel)
		{
			if (data.symbolicSampleSize == kSample64)
			{
				for (int32 sample = 0; sample < data.numSamples; ++sample)
					data.outputs[0].channelBuffers64[channel][sample] = data.inputs[0].channelBuffers64[channel][sample] * state.gain;
			}
			else
			{
				for (int32 sample = 0; sample < data.numSamples; ++sample)
					data.outputs[0].channelBuffers32[channel][sample] = static_cast<float>(data.inputs[0].channelBuffers32[channel][sample] * state.gain);
			}
		}
		if (nanOutputMode)
		{
			for (int32 sample = 0; sample < data.numSamples; ++sample)
			{
				if (data.symbolicSampleSize == kSample64)
					data.outputs[0].channelBuffers64[0][sample] = (std::numeric_limits<double>::quiet_NaN)();
				else
					data.outputs[0].channelBuffers32[0][sample] = (std::numeric_limits<float>::quiet_NaN)();
			}
		}
		return kResultOk;
	}
	uint32 PLUGIN_API getTailSamples() override { return kNoTail; }

	tresult PLUGIN_API setComponentState(IBStream* stream) override { return controllerDelegate->setComponentState(stream); }
	int32 PLUGIN_API getParameterCount() override { return controllerDelegate->getParameterCount(); }
	tresult PLUGIN_API getParameterInfo(int32 index, ParameterInfo& info) override { return controllerDelegate->getParameterInfo(index, info); }
	tresult PLUGIN_API getParamStringByValue(ParamID id, ParamValue value, String128 string) override
	{
		return controllerDelegate->getParamStringByValue(id, value, string);
	}
	tresult PLUGIN_API getParamValueByString(ParamID id, TChar* string, ParamValue& value) override
	{
		return controllerDelegate->getParamValueByString(id, string, value);
	}
	ParamValue PLUGIN_API normalizedParamToPlain(ParamID id, ParamValue value) override
	{
		return controllerDelegate->normalizedParamToPlain(id, value);
	}
	ParamValue PLUGIN_API plainParamToNormalized(ParamID id, ParamValue value) override
	{
		return controllerDelegate->plainParamToNormalized(id, value);
	}
	ParamValue PLUGIN_API getParamNormalized(ParamID id) override { return controllerDelegate->getParamNormalized(id); }
	tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue value) override
	{
		return controllerDelegate->setParamNormalized(id, value);
	}
	tresult PLUGIN_API setComponentHandler(IComponentHandler* handler) override
	{
		// The delegate owns the handler reference for the combined component.
		if (editInGetStateMode)
			componentHandler = handler;
		return controllerDelegate->setComponentHandler(handler);
	}
	IPlugView* PLUGIN_API createView(FIDString name) override
	{
		return !doubleInitialized ? controllerDelegate->createView(name) : nullptr;
	}

private:
	void* allocation = nullptr;
	~TestComponent() override
	{
		if (allocation)
			VirtualFree(allocation, 0, MEM_RELEASE);
		if (controllerDelegate != nullptr)
			controllerDelegate->release();
		if (uiThreadCounted)
		{
			std::lock_guard<std::mutex> lock(uiThreadMutex);
			if (uiThreadCounters.boundThread != 0 && uiThreadCounters.boundThread != GetCurrentThreadId())
				++uiThreadCounters.releaseViolations;
			if (--uiThreadCounters.liveComponents == 0)
				uiThreadCounters.boundThread = 0;
		}
	}
	bool uiThreadCounted = false;
	bool uiThreadFirst = false;
	bool combinedController = false;
	bool supportsDouble = true;
	bool doubleInitialized = false;
	IEditController* controllerDelegate = nullptr;
	IComponentHandler* componentHandler = nullptr;
	std::atomic<int> getStateDepth{0};
	bool initialized = false;
	bool proposedLayout = false;
	bool faulted = false;
	bool stateRestored = false;
	std::atomic<bool> active{false};
	std::atomic<bool> processing{false};
	ProcessSetup setup{};
	PluginState state{};
	long long tonePosition = 0;
};

/*
    Mirrors the bus contract of upmixer plugins such as the OpenSpatial
    Upmixer: the plugin wants one multichannel (7.1) bus pair, with only L/R
    of the input carrying signal, and fills the remaining physical channels
    itself. Like a typical JUCE build it also accepts a plain stereo layout,
    which is exactly what allows a host that only ever proposes stereo to
    silently degrade it into several blind stereo instances. The downmix
    direction is accepted as well so the host tests can exercise both forms
    of an explicit asymmetric contract deterministically.
*/
class TestUpmixerComponent final : public IComponent, public IAudioProcessor, private RefCounted
{
public:
	TestUpmixerComponent()
	{
		++upmixerComponentCount;
	}

	tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override
	{
		if (obj == nullptr)
			return kInvalidArgument;
		if (iidIs(iid, FUnknown::iid) || iidIs(iid, IPluginBase::iid) || iidIs(iid, IComponent::iid))
			*obj = static_cast<IComponent*>(this);
		else if (iidIs(iid, IAudioProcessor::iid))
			*obj = static_cast<IAudioProcessor*>(this);
		else
		{
			*obj = nullptr;
			return kNoInterface;
		}
		addRef();
		return kResultOk;
	}
	uint32 PLUGIN_API addRef() override { return retain(); }
	uint32 PLUGIN_API release() override { return drop(); }

	tresult PLUGIN_API initialize(FUnknown* context) override
	{
		if (context == nullptr || initialized)
			return kResultFalse;
		initialized = true;
		return kResultOk;
	}
	tresult PLUGIN_API terminate() override { initialized = false; return kResultOk; }
	tresult PLUGIN_API getControllerClassId(TUID) override { return kNoInterface; }
	tresult PLUGIN_API setIoMode(IoMode) override { return kResultOk; }
	static int32 audioBusCount() { return auxBusMode ? 4 : 1; }
	int32 PLUGIN_API getBusCount(MediaType type, BusDirection) override { return type == kAudio ? audioBusCount() : 0; }
	tresult PLUGIN_API getBusInfo(MediaType type, BusDirection direction, int32 index, BusInfo& info) override
	{
		if (type != kAudio || index < 0 || index >= audioBusCount())
			return kInvalidArgument;
		std::memset(&info, 0, sizeof(info));
		info.mediaType = kAudio;
		info.direction = direction;
		if (index > 0)
		{
			info.channelCount = 1;
			info.busType = kAux;
			info.flags = direction == kOutput ? BusInfo::kDefaultActive : 0;
			copyString128(info.name, L"LF aux");
			return kResultOk;
		}
		info.channelCount = busInfoMismatchMode && direction == kOutput
			? 2 : SpeakerArr::getChannelCount(direction == kInput ? inputArrangement : outputArrangement);
		info.busType = kMain;
		info.flags = BusInfo::kDefaultActive;
		copyString128(info.name, direction == kInput ? L"Upmix In" : L"Upmix Out");
		return kResultOk;
	}
	tresult PLUGIN_API getRoutingInfo(RoutingInfo&, RoutingInfo&) override { return kNotImplemented; }
	tresult PLUGIN_API activateBus(MediaType type, BusDirection, int32 index, TBool) override
	{
		return type == kAudio && index >= 0 && index < audioBusCount() ? kResultOk : kInvalidArgument;
	}
	tresult PLUGIN_API setActive(TBool state) override
	{
		if (state && faultActiveMode)
			RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
		if (state && rejectActiveMode)
			return kResultFalse;
		active.store(state != 0);
		return kResultOk;
	}
	tresult PLUGIN_API setState(IBStream*) override { return kResultOk; }
	tresult PLUGIN_API getState(IBStream* stream) override
	{
		const uint32 marker = 0x584D5055; // UPMX
		return writeState(stream, marker);
	}

	tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
		SpeakerArrangement* outputs, int32 numOuts) override
	{
		const int32 busCount = audioBusCount();
		if (numIns < 1 || numOuts < 1 || numIns > busCount || numOuts > busCount
			|| inputs == nullptr || outputs == nullptr)
			return kResultFalse;
		for (int32 bus = 1; bus < numIns; bus++)
		{
			if (inputs[bus] != SpeakerArr::kMono)
				return kResultFalse;
		}
		for (int32 bus = 1; bus < numOuts; bus++)
		{
			if (outputs[bus] != SpeakerArr::kMono)
				return kResultFalse;
		}
		const auto isSurround = [](SpeakerArrangement a)
		{
			return a == SpeakerArr::k71Music || a == SpeakerArr::k71Cine;
		};
		// Accepted layouts cover symmetric stereo and 7.1 plus both asymmetric
		// directions. The upmix direction mirrors the real DAW-style contract.
		const bool symmetric = inputs[0] == outputs[0]
			&& (inputs[0] == SpeakerArr::kStereo || isSurround(inputs[0]));
		const bool stereoIntoSurround = inputs[0] == SpeakerArr::kStereo && isSurround(outputs[0]);
		const bool surroundIntoStereo = isSurround(inputs[0]) && outputs[0] == SpeakerArr::kStereo;
		if (!symmetric && !stereoIntoSurround && !surroundIntoStereo)
			return kResultFalse;
		inputArrangement = inputs[0];
		outputArrangement = outputs[0];
		if (numIns != busCount || numOuts != busCount)
		{
			++auxBusPartialProposalCount;
			return kResultFalse;
		}
		return kResultOk;
	}
	tresult PLUGIN_API getBusArrangement(BusDirection direction, int32 index, SpeakerArrangement& current) override
	{
		if (index < 0 || index >= audioBusCount())
			return kInvalidArgument;
		if (index > 0)
		{
			current = SpeakerArr::kMono;
			return kResultOk;
		}
		current = direction == kInput ? inputArrangement : outputArrangement;
		return kResultOk;
	}
	tresult PLUGIN_API canProcessSampleSize(int32 size) override
	{
		return size == kSample32 || size == kSample64 ? kResultOk : kResultFalse;
	}
	// LatencyUpmixer.vst3 mode reports 512 samples of latency without adding
	// any: the host test sees whether the compensation delays the channels
	// the plugin did not write, and only those.
	uint32 PLUGIN_API getLatencySamples() override { return latency512Mode ? 512 : 0; }
	tresult PLUGIN_API setupProcessing(ProcessSetup& newSetup) override
	{
		if (rejectSetupMode)
			return kResultFalse;
		setup = newSetup;
		return kResultOk;
	}
	tresult PLUGIN_API setProcessing(TBool state) override
	{
		if (state && rejectProcessingMode)
			return kResultFalse;
		processing.store(state != 0);
		return active.load() ? kResultOk : kResultFalse;
	}
	tresult PLUGIN_API process(ProcessData& data) override
	{
		if (faultProcessMode)
			RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
		if (data.numSamples == 0 && data.numInputs == 0 && data.numOutputs == 0)
			return kResultOk;
		if (!processing.load() || data.symbolicSampleSize != setup.symbolicSampleSize)
			return kResultFalse;
		++upmixerProcessCount;
		const int32 inputChannels = SpeakerArr::getChannelCount(inputArrangement);
		const int32 outputChannels = SpeakerArr::getChannelCount(outputArrangement);
		// The host must hand over the full negotiated bus widths; anything
		// narrower means it broke the arrangement contract.
		if (data.numInputs != 1 || data.numOutputs != 1 || data.inputs == nullptr || data.outputs == nullptr
			|| data.inputs[0].numChannels != inputChannels || data.outputs[0].numChannels != outputChannels)
			return kResultFalse;
		// Like the real plugin, the upmix engine runs only on the DAW-style
		// layout (stereo input bus, multichannel output bus). On a symmetric
		// multichannel layout the plugin accepts the buses but passes the
		// front pair through and leaves every other channel silent - the
		// exact behavior the probe measured on the OpenSpatial Upmixer.
		const bool engineEngaged = inputChannels == 2 && outputChannels == 8;
		for (int32 sample = 0; sample < data.numSamples; ++sample)
		{
			const double left = data.symbolicSampleSize == kSample64
				? data.inputs[0].channelBuffers64[0][sample] : data.inputs[0].channelBuffers32[0][sample];
			const double right = data.symbolicSampleSize == kSample64
				? data.inputs[0].channelBuffers64[1][sample] : data.inputs[0].channelBuffers32[1][sample];
			double values[8] = {left, right, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
			if (engineEngaged)
			{
				// Distinct per-channel markers so the host test can verify
				// both that every channel is produced and that it lands on
				// the right physical output: L R C LFE RL RR SL SR.
				values[2] = left + right;
				values[3] = 0.125 * (left + right);
				values[4] = 0.25 * left;
				values[5] = 0.25 * right;
				values[6] = 0.5 * left;
				values[7] = 0.5 * right;
			}
			for (int32 channel = 0; channel < outputChannels; ++channel)
			{
				if (data.symbolicSampleSize == kSample64)
					data.outputs[0].channelBuffers64[channel][sample] = values[channel];
				else
					data.outputs[0].channelBuffers32[channel][sample] = static_cast<float>(values[channel]);
			}
		}
		return kResultOk;
	}
	uint32 PLUGIN_API getTailSamples() override { return kNoTail; }

private:
	~TestUpmixerComponent() override = default;

	bool initialized = false;
	std::atomic<bool> active{false};
	std::atomic<bool> processing{false};
	ProcessSetup setup{};
	// What the plug-in comes up with, until the host proposes something else.
	SpeakerArrangement inputArrangement = symmetricUpmixerMode ? SpeakerArr::k71Music : SpeakerArr::kStereo;
	SpeakerArrangement outputArrangement = SpeakerArr::k71Music;
};

// Surround41.vst3 mode: a symmetric component that accepts stereo, 4.1 Music
// and 5.0 layouts, records the accepted arrangement for the host tests, and
// writes a distinct constant into every output slot keyed by that slot's
// speaker role - so a test can prove which EAPO channel received which role.
class TestSurround41Component final : public IComponent, public IAudioProcessor, private RefCounted
{
public:
	tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override
	{
		if (obj == nullptr)
			return kInvalidArgument;
		if (iidIs(iid, FUnknown::iid) || iidIs(iid, IPluginBase::iid) || iidIs(iid, IComponent::iid))
			*obj = static_cast<IComponent*>(this);
		else if (iidIs(iid, IAudioProcessor::iid))
			*obj = static_cast<IAudioProcessor*>(this);
		else
		{
			*obj = nullptr;
			return kNoInterface;
		}
		addRef();
		return kResultOk;
	}
	uint32 PLUGIN_API addRef() override { return retain(); }
	uint32 PLUGIN_API release() override { return drop(); }

	tresult PLUGIN_API initialize(FUnknown* context) override
	{
		if (context == nullptr || initialized)
			return kResultFalse;
		initialized = true;
		return kResultOk;
	}
	tresult PLUGIN_API terminate() override { initialized = false; return kResultOk; }
	tresult PLUGIN_API getControllerClassId(TUID) override { return kNoInterface; }
	tresult PLUGIN_API setIoMode(IoMode) override { return kResultOk; }
	int32 PLUGIN_API getBusCount(MediaType type, BusDirection) override { return type == kAudio ? 1 : 0; }
	tresult PLUGIN_API getBusInfo(MediaType type, BusDirection direction, int32 index, BusInfo& info) override
	{
		if (type != kAudio || index != 0)
			return kInvalidArgument;
		std::memset(&info, 0, sizeof(info));
		info.mediaType = kAudio;
		info.direction = direction;
		info.channelCount = SpeakerArr::getChannelCount(arrangement);
		info.busType = kMain;
		info.flags = BusInfo::kDefaultActive;
		copyString128(info.name, direction == kInput ? L"Surround In" : L"Surround Out");
		return kResultOk;
	}
	tresult PLUGIN_API getRoutingInfo(RoutingInfo&, RoutingInfo&) override { return kNotImplemented; }
	tresult PLUGIN_API activateBus(MediaType type, BusDirection, int32 index, TBool) override
	{
		return type == kAudio && index == 0 ? kResultOk : kInvalidArgument;
	}
	tresult PLUGIN_API setActive(TBool state) override
	{
		if (state && faultActiveMode)
			RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
		if (state && rejectActiveMode)
			return kResultFalse;
		active.store(state != 0);
		return kResultOk;
	}
	tresult PLUGIN_API setState(IBStream*) override { return kResultOk; }
	tresult PLUGIN_API getState(IBStream* stream) override
	{
		const uint32 marker = 0x31345253; // SR41
		return writeState(stream, marker);
	}

	tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
		SpeakerArrangement* outputs, int32 numOuts) override
	{
		if (numIns != 1 || numOuts != 1 || inputs == nullptr || outputs == nullptr
			|| inputs[0] != outputs[0])
			return kResultFalse;
		const bool accepted = surround41CineOnlyMode
			? outputs[0] == SpeakerArr::kStereo || outputs[0] == SpeakerArr::k41Cine
			: outputs[0] == SpeakerArr::kStereo
				|| outputs[0] == SpeakerArr::k41Music || outputs[0] == SpeakerArr::k50;
		if (!accepted)
			return kResultFalse;
		arrangement = outputs[0];
		surround41AcceptedOutputArrangement.store(
			static_cast<unsigned long long>(arrangement));
		return kResultOk;
	}
	tresult PLUGIN_API getBusArrangement(BusDirection, int32 index, SpeakerArrangement& current) override
	{
		if (index != 0)
			return kInvalidArgument;
		current = arrangement;
		return kResultOk;
	}
	tresult PLUGIN_API canProcessSampleSize(int32 size) override
	{
		return size == kSample32 || size == kSample64 ? kResultOk : kResultFalse;
	}
	uint32 PLUGIN_API getLatencySamples() override { return 0; }
	tresult PLUGIN_API setupProcessing(ProcessSetup& newSetup) override
	{
		if (rejectSetupMode)
			return kResultFalse;
		setup = newSetup;
		return kResultOk;
	}
	tresult PLUGIN_API setProcessing(TBool state) override
	{
		if (state && rejectProcessingMode)
			return kResultFalse;
		processing.store(state != 0);
		return active.load() ? kResultOk : kResultFalse;
	}
	tresult PLUGIN_API process(ProcessData& data) override
	{
		if (faultProcessMode)
			RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
		if (data.numSamples == 0 && data.numInputs == 0 && data.numOutputs == 0)
			return kResultOk;
		if (!processing.load() || data.symbolicSampleSize != setup.symbolicSampleSize)
			return kResultFalse;

		const int32 channelCount = SpeakerArr::getChannelCount(arrangement);
		if (data.numInputs != 1 || data.numOutputs != 1 || data.inputs == nullptr || data.outputs == nullptr
			|| data.inputs[0].numChannels != channelCount || data.outputs[0].numChannels != channelCount)
			return kResultFalse;

		const struct
		{
			Speaker speaker = 0;
			double value = 0.0;
		} roles[] = {
			{kSpeakerL, 0.125},
			{kSpeakerR, 0.25},
			{kSpeakerC, 0.75},
			{kSpeakerLfe, 0.5},
			{kSpeakerLs, 0.375},
			{kSpeakerRs, 0.4375}
		};

		for (int32 channel = 0; channel < channelCount; channel++)
		{
			double value = 0.0;
			for (const auto& role : roles)
			{
				if (SpeakerArr::getSpeakerIndex(role.speaker, arrangement) == channel)
				{
					value = role.value;
					break;
				}
			}

			if (data.symbolicSampleSize == kSample64)
			{
				for (int32 sample = 0; sample < data.numSamples; sample++)
					data.outputs[0].channelBuffers64[channel][sample] = value;
			}
			else
			{
				for (int32 sample = 0; sample < data.numSamples; sample++)
					data.outputs[0].channelBuffers32[channel][sample] = static_cast<float>(value);
			}
		}
		return kResultOk;
	}
	uint32 PLUGIN_API getTailSamples() override { return kNoTail; }

private:
	~TestSurround41Component() override = default;

	bool initialized = false;
	std::atomic<bool> active{false};
	std::atomic<bool> processing{false};
	ProcessSetup setup{};
	SpeakerArrangement arrangement = SpeakerArr::kStereo;
};

class TestController final : public IEditController, private RefCounted
{
public:
	tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override
	{
		if (obj == nullptr)
			return kInvalidArgument;
		if (iidIs(iid, FUnknown::iid) || iidIs(iid, IPluginBase::iid) || iidIs(iid, IEditController::iid))
			*obj = static_cast<IEditController*>(this);
		else
		{
			*obj = nullptr;
			return kNoInterface;
		}
		addRef();
		return kResultOk;
	}
	uint32 PLUGIN_API addRef() override { return retain(); }
	uint32 PLUGIN_API release() override { return drop(); }

	tresult PLUGIN_API initialize(FUnknown* context) override
	{
		if (context == nullptr || initialized)
			return kResultFalse;
		if (faultControllerInitializeMode)
			RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
		IPlugInterfaceSupport* support = nullptr;
		hasHostInterfaceSupport = context->queryInterface(IPlugInterfaceSupport::iid,
			reinterpret_cast<void**>(&support)) == kResultOk && support != nullptr;
		if (support != nullptr)
		{
			hasHostInterfaceSupport = support->isPlugInterfaceSupported(IPlugView::iid) == kResultTrue;
			support->release();
		}
		if (!hasHostInterfaceSupport)
			return kResultFalse;
		initialized = true;
		return kResultOk;
	}
	tresult PLUGIN_API terminate() override { initialized = false; return kResultOk; }
	tresult PLUGIN_API setComponentState(IBStream* stream) override { return readState(stream, state) ? kResultOk : kResultFalse; }
	// Controller-private state deliberately has no component gain. A host must
	// call setComponentState when restoring audio state so the GUI stays in sync.
	tresult PLUGIN_API setState(IBStream* stream) override
	{
		privateStateDirty = readControllerState(stream, privateState);
		return privateStateDirty ? kResultOk : kResultFalse;
	}
	tresult PLUGIN_API getState(IBStream* stream) override
	{
		return privateStateDirty ? writeState(stream, privateState) : kNotImplemented;
	}
	int32 PLUGIN_API getParameterCount() override { return readOnlyMeterMode ? 2 : 1; }
	tresult PLUGIN_API getParameterInfo(int32 index, ParameterInfo& info) override
	{
		if (index < 0 || index >= getParameterCount())
			return kInvalidArgument;
		std::memset(&info, 0, sizeof(info));
		if (index == 1)
		{
			info.id = meterParamId;
			copyString128(info.title, L"Meter");
			copyString128(info.shortTitle, L"Meter");
			info.flags = ParameterInfo::kIsReadOnly;
		}
		else
		{
			info.id = gainParamId;
			copyString128(info.title, L"Gain");
			copyString128(info.shortTitle, L"Gain");
			info.defaultNormalizedValue = 1.0;
			info.flags = ParameterInfo::kCanAutomate;
		}
		return kResultOk;
	}
	tresult PLUGIN_API getParamStringByValue(ParamID id, ParamValue value, String128 string) override
	{
		if (id != gainParamId)
			return kInvalidArgument;
		swprintf_s(reinterpret_cast<wchar_t*>(string), 128, L"%.2f", value);
		return kResultOk;
	}
	tresult PLUGIN_API getParamValueByString(ParamID id, TChar* string, ParamValue& value) override
	{
		if (id != gainParamId || string == nullptr)
			return kInvalidArgument;
		value = wcstod(reinterpret_cast<wchar_t*>(string), nullptr);
		return kResultOk;
	}
	ParamValue PLUGIN_API normalizedParamToPlain(ParamID, ParamValue value) override { return value; }
	ParamValue PLUGIN_API plainParamToNormalized(ParamID, ParamValue value) override { return value; }
	ParamValue PLUGIN_API getParamNormalized(ParamID id) override
	{
		return id == gainParamId ? state.gain : id == meterParamId ? meterValue : 0.0;
	}
	tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue value) override
	{
		if (id == meterParamId)
			return kResultFalse;
		if (id != gainParamId)
			return kInvalidArgument;
		state.gain = value;
		return kResultOk;
	}
	tresult PLUGIN_API setComponentHandler(IComponentHandler* newHandler) override
	{
		if (handler != nullptr)
			handler->release();
		handler = newHandler;
		if (handler != nullptr)
		{
			handler->addRef();
			if (retainHandlerMode && retainedHandler == nullptr)
			{
				retainedHandler = handler;
				retainedHandler->addRef();
			}
			IComponentHandler2* extendedHandler = nullptr;
			hasExtendedHandler = handler->queryInterface(IComponentHandler2::iid,
				reinterpret_cast<void**>(&extendedHandler)) == kResultOk && extendedHandler != nullptr;
			if (extendedHandler != nullptr)
				extendedHandler->release();
		}
		else
			hasExtendedHandler = false;
		return hasExtendedHandler || handler == nullptr ? kResultOk : kResultFalse;
	}
	IPlugView* PLUGIN_API createView(FIDString name) override
	{
		return hasHostInterfaceSupport && hasExtendedHandler && name != nullptr && std::strcmp(name, ViewType::kEditor) == 0
			? new TestView(&state, handler, &privateState, &privateStateDirty, &meterValue) : nullptr;
	}

private:
	~TestController() override
	{
		if (handler != nullptr)
			handler->release();
	}
	bool initialized = false;
	bool hasHostInterfaceSupport = false;
	IComponentHandler* handler = nullptr;
	bool hasExtendedHandler = false;
	PluginState state{};
	ControllerPrivateState privateState{};
	bool privateStateDirty = false;
	ParamValue meterValue = 0.0;
};

IEditController* createTestController()
{
	return new TestController();
}

class TestFactory final : public IPluginFactory3
{
public:
	tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override
	{
		if (obj == nullptr)
			return kInvalidArgument;
		if (iidIs(iid, FUnknown::iid) || iidIs(iid, IPluginFactory::iid))
			*obj = static_cast<IPluginFactory*>(this);
		else if (iidIs(iid, IPluginFactory2::iid))
			*obj = static_cast<IPluginFactory2*>(this);
		else if (iidIs(iid, IPluginFactory3::iid))
			*obj = static_cast<IPluginFactory3*>(this);
		else
		{
			*obj = nullptr;
			return kNoInterface;
		}
		addRef();
		return kResultOk;
	}
	uint32 PLUGIN_API addRef() override { return ++refCount; }
	uint32 PLUGIN_API release() override { return --refCount; }
	static const TUID& audioCid() { return upmixerMode ? upmixerCid : componentCid; }
	tresult PLUGIN_API getFactoryInfo(PFactoryInfo* info) override
	{
		if (info == nullptr)
			return kInvalidArgument;
		*info = PFactoryInfo("EqualizerAPO-XT Tests", "https://example.invalid", "test@example.invalid", PFactoryInfo::kNoFlags);
		return kResultOk;
	}
	int32 PLUGIN_API countClasses() override
	{
		if (faultCountClassesMode)
		{
			void* allocation = nullptr;
			allocateAndFault(allocation);
			return 0;
		}
		if (throwCountClassesMode)
			throw std::runtime_error("fault during countClasses");
		return noClassesMode ? 0 : 2;
	}
	tresult PLUGIN_API getClassInfo(int32 index, PClassInfo* info) override
	{
		if (info == nullptr || index < 0 || index > 1)
			return kInvalidArgument;
		*info = index == 0
			? PClassInfo(audioCid(), PClassInfo::kManyInstances, kVstAudioEffectClass,
				symmetricUpmixerMode ? "Test Upmixer" : upmixerMode ? "Test Immersive" : "TestVst3Plugin")
			: PClassInfo(controllerCid, PClassInfo::kManyInstances, kVstComponentControllerClass, "TestVst3Controller");
		if (fullNameMode)
			std::memset(info->name, 'N', sizeof(info->name));
		return kResultOk;
	}
	tresult PLUGIN_API createInstance(FIDString cid, FIDString iid, void** obj) override
	{
		if (faultCreateInstanceMode)
			RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
		if (cid == nullptr || iid == nullptr || obj == nullptr)
			return kInvalidArgument;
		*obj = nullptr;
		if (!hostContextSet && !hostContextNotImplementedMode)
			return kResultFalse;
		FUnknown* instance = nullptr;
		if (FUnknownPrivate::iidEqual(cid, audioCid()))
		{
			if (surround41Mode)
				instance = static_cast<IComponent*>(new TestSurround41Component());
			else if (upmixerMode)
				instance = static_cast<IComponent*>(new TestUpmixerComponent());
			else
			{
				const ComponentScenario scenarios[] = {
					ComponentScenario::splitDouble,
					ComponentScenario::combinedDouble,
					ComponentScenario::splitFloat
				};
				const ComponentScenario scenario = rejectControllerCreation ? ComponentScenario::splitDouble
					: editInGetStateMode ? ComponentScenario::combinedDouble
					: floatOnlyMode ? ComponentScenario::splitFloat : scenarios[componentInstanceCount++ % 3];
				instance = static_cast<IComponent*>(new TestComponent(scenario));
			}
		}
		else if (FUnknownPrivate::iidEqual(cid, controllerCid))
		{
			if (rejectControllerCreation)
				return kResultFalse;
			instance = static_cast<IEditController*>(new TestController());
		}
		else
			return kNoInterface;
		tresult result = instance->queryInterface(iid, obj);
		instance->release();
		return result;
	}
	tresult PLUGIN_API getClassInfo2(int32 index, PClassInfo2* info) override
	{
		if (info == nullptr || index < 0 || index > 1)
			return kInvalidArgument;
		PClassInfo basic;
		getClassInfo(index, &basic);
		std::memset(info, 0, sizeof(*info));
		copyTuid(info->cid, basic.cid);
		info->cardinality = basic.cardinality;
		strcpy_s(info->category, basic.category);
		std::memcpy(info->name, basic.name, sizeof(info->name));
		strcpy_s(info->subCategories, index == 0 ? (declaredUpmixerMode ? "Fx|Up-Downmix" : "Fx") : "");
		strcpy_s(info->vendor, "EqualizerAPO-XT Tests");
		strcpy_s(info->version, "1.0.0");
		strcpy_s(info->sdkVersion, "VST 3.8");
		return kResultOk;
	}
	tresult PLUGIN_API getClassInfoUnicode(int32 index, PClassInfoW* info) override
	{
		if (info == nullptr)
			return kInvalidArgument;
		PClassInfo2 ascii;
		if (getClassInfo2(index, &ascii) != kResultOk)
			return kInvalidArgument;
		info->fromAscii(ascii);
		return kResultOk;
	}
	tresult PLUGIN_API setHostContext(FUnknown* context) override
	{
		if (context == nullptr)
		{
			hostContextSet = false;
			return kResultOk;
		}
		if (hostContextNotImplementedMode)
			return kNotImplemented;
		if (hostContextSetCount++ != 0)
			return kResultFalse;
		IHostApplication* host = nullptr;
		hostContextSet = context->queryInterface(IHostApplication::iid, reinterpret_cast<void**>(&host)) == kResultOk
			&& host != nullptr;
		if (host != nullptr)
		{
			TUID messageIid;
			IMessage::iid.toTUID(messageIid);
			IMessage* message = nullptr;
			hostContextSet = hostContextSet
				&& host->createInstance(messageIid, messageIid, reinterpret_cast<void**>(&message)) == kResultOk
				&& message != nullptr && message->getAttributes() != nullptr;
			// createInstance writes message through the void** above, which
			// cppcheck 2.22 does not follow.
			// cppcheck-suppress knownConditionTrueFalse
			if (message != nullptr)
				message->release();
			host->release();
		}
		return hostContextSet ? kResultOk : kResultFalse;
	}

private:
	std::atomic<uint32> refCount{1};
	bool hostContextSet = false;
	int hostContextSetCount = 0;
	int componentInstanceCount = 0;
};

TestFactory factory;
}

extern "C" __declspec(dllexport) bool InitDll()
{
	HMODULE currentModule = nullptr;
	wchar_t modulePath[MAX_PATH] = {};
	if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		reinterpret_cast<LPCWSTR>(&InitDll), &currentModule) != FALSE)
		GetModuleFileNameW(currentModule, modulePath, MAX_PATH);
	// Parent directory names are not fixture selectors. testModeUsesModuleFilenameOnly
	// reproduces a RejectInit name in a parent directory (audit #467 TD-68).
	const wchar_t* separator = wcsrchr(modulePath, L'\\');
	const wchar_t* moduleName = separator != nullptr ? separator + 1 : modulePath;
	if (wcsstr(moduleName, testvst3::mode::faultInitDll) != nullptr)
		RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
	++moduleInitAttempts;
	faultAllocationMode = wcsstr(moduleName, testvst3::mode::faultAllocation) != nullptr;
	faultCountClassesMode = wcsstr(moduleName, testvst3::mode::faultCountClasses) != nullptr;
	throwCountClassesMode = wcsstr(moduleName, testvst3::mode::throwCountClasses) != nullptr;
	faultInitializeMode = wcsstr(moduleName, testvst3::mode::faultInitialize) != nullptr;
	faultControllerInitializeMode = wcsstr(moduleName, testvst3::mode::faultControllerInitialize) != nullptr;
	faultCreateInstanceMode = wcsstr(moduleName, testvst3::mode::faultCreateInstance) != nullptr;
	faultGetPluginFactoryMode = wcsstr(moduleName, testvst3::mode::faultGetPluginFactory) != nullptr;
	faultNegotiationMode = wcsstr(moduleName, testvst3::mode::faultNegotiation) != nullptr;
	faultProcessMode = wcsstr(moduleName, testvst3::mode::faultProcess) != nullptr;
	nanOutputMode = wcsstr(moduleName, testvst3::mode::nanOutput) != nullptr;
	stateLatencyMode = wcsstr(moduleName, testvst3::mode::stateLatency) != nullptr;
	fpStateProcessMode = wcsstr(moduleName, testvst3::mode::fpStateProcess) != nullptr;
	stackOverflowProcessMode = wcsstr(moduleName, testvst3::mode::stackOverflowProcess) != nullptr;
	faultActiveMode = wcsstr(moduleName, testvst3::mode::faultActive) != nullptr;
	faultDeactivateMode = wcsstr(moduleName, testvst3::mode::faultDeactivate) != nullptr;
	faultTerminateMode = wcsstr(moduleName, testvst3::mode::faultTerminate) != nullptr;
	faultRemovedMode = wcsstr(moduleName, testvst3::mode::faultRemoved) != nullptr;
	faultExitDllMode = wcsstr(moduleName, testvst3::mode::faultExitDll) != nullptr;
	noClassesMode = wcsstr(moduleName, testvst3::mode::noClassesFaultExitDll) != nullptr;
	faultPrepareMode = wcsstr(moduleName, testvst3::mode::faultPrepare) != nullptr;
	throwPrepareMode = wcsstr(moduleName, testvst3::mode::throwPrepare) != nullptr;
	faultLatencyMode = wcsstr(moduleName, testvst3::mode::faultLatency) != nullptr;
	faultStateMode = wcsstr(moduleName, testvst3::mode::faultState) != nullptr;
	refuseStateMode = wcsstr(moduleName, testvst3::mode::refuseState) != nullptr;
	fullNameMode = wcsstr(moduleName, testvst3::mode::fullName) != nullptr;
	spuriousDirtyMode = wcsstr(moduleName, testvst3::mode::spuriousDirty) != nullptr;
	readOnlyMeterMode = wcsstr(moduleName, testvst3::mode::readOnlyMeter) != nullptr;
	volatileStateMode = wcsstr(moduleName, testvst3::mode::volatileState) != nullptr;
	editInGetStateMode = wcsstr(moduleName, testvst3::mode::editInGetState) != nullptr;
	floatOnlyMode = wcsstr(moduleName, testvst3::mode::floatOnly) != nullptr;
	if (wcsstr(moduleName, testvst3::mode::rejectInit) != nullptr)
		return false;
	wcscpy_s(loadedModulePath, modulePath);
	rejectControllerCreation = wcsstr(moduleName, testvst3::mode::rejectControllerCreation) != nullptr;
	rejectComponentInitialize = wcsstr(moduleName, testvst3::mode::rejectComponent) != nullptr;
	rejectSecondInitialize = wcsstr(moduleName, testvst3::mode::rejectSecondInitialize) != nullptr;
	throwSecondInitialize = wcsstr(moduleName, testvst3::mode::throwSecondInitialize) != nullptr;
	componentInitializeCount = 0;
	componentStateUnavailable = wcsstr(moduleName, testvst3::mode::controllerState) != nullptr;
	busInfoMismatchMode = wcsstr(moduleName, testvst3::mode::busInfoMismatch) != nullptr;
	upmixerMode = wcsstr(moduleName, testvst3::mode::upmixer) != nullptr || busInfoMismatchMode;
	declaredUpmixerMode = wcsstr(moduleName, testvst3::mode::declaredUpmixer) != nullptr;
	symmetricUpmixerMode = wcsstr(moduleName, testvst3::mode::symmetricUpmixer) != nullptr;
	panelOrderMode = wcsstr(moduleName, testvst3::mode::panelOrder) != nullptr;
	panelCalls = {};
	rejectSetupMode = wcsstr(moduleName, testvst3::mode::rejectSetup) != nullptr;
	rejectActiveMode = wcsstr(moduleName, testvst3::mode::rejectActive) != nullptr;
	rejectProcessingMode = wcsstr(moduleName, testvst3::mode::rejectProcessing) != nullptr;
	unimplementedProcessingMode = wcsstr(moduleName, testvst3::mode::unimplementedProcessing) != nullptr;
	surround41CineOnlyMode = wcsstr(moduleName, testvst3::mode::surround41CineOnly) != nullptr;
	surround41Mode = wcsstr(moduleName, testvst3::mode::surround41) != nullptr || surround41CineOnlyMode;
	toneGeneratorMode = wcsstr(moduleName, testvst3::mode::toneGenerator) != nullptr;
	latency512Mode = wcsstr(moduleName, testvst3::mode::latencyUpmixer) != nullptr;
	auxBusMode = wcsstr(moduleName, testvst3::mode::auxBusUpmixer) != nullptr;
	auxBusPartialProposalCount.store(0);
	retainHandlerMode = wcsstr(moduleName, testvst3::mode::retainHandler) != nullptr;
	wchar_t uiThreadMode[8] = {};
	uiThreadBoundMode = GetEnvironmentVariableW(L"EAPO_TEST_VST3_UI_THREAD_BOUND", uiThreadMode,
		static_cast<DWORD>(sizeof(uiThreadMode) / sizeof(uiThreadMode[0]))) > 0
		&& wcscmp(uiThreadMode, L"1") == 0;
	uiThreadCounters = {};
	wchar_t hostContextMode[32] = {};
	hostContextNotImplementedMode = GetEnvironmentVariableW(L"EAPO_TEST_VST3_HOST_CONTEXT", hostContextMode,
		static_cast<DWORD>(sizeof(hostContextMode) / sizeof(hostContextMode[0]))) > 0
		&& wcscmp(hostContextMode, L"notimpl") == 0;
	ignoreParameterFlushMode = wcsstr(moduleName, testvst3::mode::ignoreParameterFlush) != nullptr;
	wchar_t panelText[8] = {};
	const bool panelSet = GetEnvironmentVariableW(L"EAPO_TEST_VST3_PANEL", panelText,
		static_cast<DWORD>(sizeof(panelText) / sizeof(panelText[0]))) > 0;
	panelFaultMode = panelSet && wcscmp(panelText, L"fault") == 0;
	panelAlphaMode = panelSet && wcscmp(panelText, L"alpha") == 0;
	panelMode = panelFaultMode || panelAlphaMode || (panelSet && wcscmp(panelText, L"1") == 0);
	volatileStateReadCount.store(0);
	editsRaisedInsideGetState.store(0);
	processCallsInsideGetState.store(0);
	readOnlyMeterAttachCount.store(0);
	upmixerProcessCount.store(0);
	surround41AcceptedOutputArrangement.store(
		static_cast<unsigned long long>(SpeakerArr::kStereo));
	moduleInitialized = true;
	return true;
}

extern "C" __declspec(dllexport) bool ExitDll()
{
	if (faultExitDllMode)
		dieInTeardown();
	if (loadedModulePath[0] != L'\0')
	{
		wchar_t markerPath[MAX_PATH + 6] = {};
		swprintf_s(markerPath, L"%s.exit", loadedModulePath);
		HANDLE marker = CreateFileW(markerPath, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
			CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (marker != INVALID_HANDLE_VALUE)
			CloseHandle(marker);
	}
	moduleInitialized = false;
	nanOutputMode = false;
	stateLatencyMode = false;
	rejectComponentInitialize = false;
	componentStateUnavailable = false;
	upmixerMode = false;
	symmetricUpmixerMode = false;
	surround41Mode = false;
	surround41CineOnlyMode = false;
	busInfoMismatchMode = false;
	toneGeneratorMode = false;
	latency512Mode = false;
	auxBusMode = false;
	retainHandlerMode = false;
	spuriousDirtyMode = false;
	readOnlyMeterMode = false;
	volatileStateMode = false;
	editInGetStateMode = false;
	hostContextNotImplementedMode = false;
	ignoreParameterFlushMode = false;
	panelMode = false;
	panelFaultMode = false;
	panelAlphaMode = false;
	return true;
}

// In-process test hook: the host test asserts that a multichannel device is
// served by exactly one full-width component instance rather than several
// stereo copies.
extern "C" __declspec(dllexport) int GetModuleInitAttempts()
{
	return moduleInitAttempts.load();
}

extern "C" __declspec(dllexport) int GetAllocationAttempts()
{
	return allocationAttempts.load();
}

extern "C" __declspec(dllexport) unsigned GetComponentInitializeCount()
{
	return componentInitializeCount;
}

extern "C" __declspec(dllexport) int GetFaultedTeardownCount()
{
	return faultedTeardownCount.load();
}

extern "C" __declspec(dllexport) void GetPanelCalls(testvst3::PanelCalls* calls)
{
	if (calls != nullptr)
		*calls = panelCalls;
}

extern "C" __declspec(dllexport) void GetUiThreadCounters(testvst3::UiThreadCounters* counters)
{
	std::lock_guard<std::mutex> lock(uiThreadMutex);
	if (counters != nullptr)
		*counters = uiThreadCounters;
}

extern "C" __declspec(dllexport) int GetUpmixerComponentCount()
{
	return upmixerComponentCount.load();
}

extern "C" __declspec(dllexport) int GetUpmixerProcessCount()
{
	return upmixerProcessCount.load();
}

// In-process test hook for AuxBusUpmixer.vst3 mode: how many
// setBusArrangements calls left the auxiliary buses out.
extern "C" __declspec(dllexport) int GetAuxBusPartialProposalCount()
{
	return auxBusPartialProposalCount.load();
}

// In-process test hook for Surround41.vst3 mode: returns the speaker mask of
// the output arrangement the component last accepted, so the host test can
// prove which layout the negotiation actually landed on.
extern "C" __declspec(dllexport) unsigned long long GetSurround41AcceptedOutputArrangement()
{
	return surround41AcceptedOutputArrangement.load();
}

// In-process test hook: how many parameter changes the processor received,
// so the host test can prove a large restored state reached it whole.
extern "C" __declspec(dllexport) int GetReceivedParameterChangeCount()
{
	return receivedParameterChangeCount.load();
}

// In-process test hook: how many unchanged edits getState raised.
extern "C" __declspec(dllexport) int GetEditsRaisedInsideGetState()
{
	return editsRaisedInsideGetState.load();
}

// In-process test hook: how many process calls arrived inside getState.
extern "C" __declspec(dllexport) int GetProcessCallsInsideGetState()
{
	return processCallsInsideGetState.load();
}

// In-process test hooks for RetainHandler.vst3 mode. The first calls the
// handler the plug-in kept - performEdit, then IComponentHandler2::setDirty -
// and returns -1 when none was kept, otherwise bit 0 set when performEdit was
// accepted and bit 1 when setDirty was. The second drops the kept reference.
extern "C" __declspec(dllexport) int CallRetainedComponentHandler()
{
	if (retainedHandler == nullptr)
		return -1;
	int accepted = 0;
	if (retainedHandler->performEdit(gainParamId, 0.5) == kResultOk)
		accepted |= 1;
	IComponentHandler2* extendedHandler = nullptr;
	if (retainedHandler->queryInterface(IComponentHandler2::iid,
		reinterpret_cast<void**>(&extendedHandler)) == kResultOk && extendedHandler != nullptr)
	{
		if (extendedHandler->setDirty(true) == kResultOk)
			accepted |= 2;
		extendedHandler->release();
	}
	return accepted;
}

extern "C" __declspec(dllexport) void ReleaseRetainedComponentHandler()
{
	if (retainedHandler != nullptr)
		retainedHandler->release();
	retainedHandler = nullptr;
}

extern "C" __declspec(dllexport) IPluginFactory* PLUGIN_API GetPluginFactory()
{
	if (faultGetPluginFactoryMode)
		RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
	if (!moduleInitialized)
		return nullptr;
	factory.addRef();
	return &factory;
}
