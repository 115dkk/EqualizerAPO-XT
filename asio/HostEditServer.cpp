/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/HostEditServer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <limits>
#include <optional>
#include <span>
#include <thread>
#include <utility>

#include "asio/HostPanel.h"
#include "asio/HostUiThread.h"
#include "filters/VSTPluginCommand.h"
#include "platform/windows/NamedPipeSecurity.h"
#include "services/logging/Logging.h"
#include "services/security/ConfigFileReference.h"
#include "vst/FaultQuarantine.h"
#include "vst/PluginCallGuard.h"
#include "vst/InstanceBringUp.h"
#include "vst/PluginUiThread.h"
#include "vst/VSTPluginInstance.h"
#include "vst/VSTPluginLibrary.h"
#include "vst/winehost/EditWire.h"

namespace eapo::asio
{
namespace
{
	using eapo::vst::editwire::FrameHeader;
	using eapo::vst::editwire::OpenRequest;
	using eapo::vst::editwire::PanelExchangeReply;
	using eapo::vst::editwire::PanelExchangeRequest;
	using eapo::vst::editwire::PanelSize;
	using eapo::vst::editwire::Parameter;
	using eapo::vst::editwire::ReplyStatus;
	using eapo::vst::editwire::RequestKind;
	using eapo::vst::editwire::SetReply;

	constexpr uint32_t maxEditSessions = 4;
	constexpr size_t maxReplyStringUnits = 1024;
	constexpr int editBlockFrames = 8192;
	constexpr DWORD panelCaptureIntervalMs = 10;
	// How long a reply waits for the UI thread to take the input and paint: a
	// new editor gets longer for its first picture than a drag for the next. An
	// editor that repaints all the time is never done and uses up the limit.
	constexpr ULONGLONG firstPaintMs = 500;
	constexpr ULONGLONG inputPaintMs = 20;
	constexpr ULONGLONG modalLoopEndMs = 2000;

	struct TransferResult
	{
		DWORD error = ERROR_SUCCESS;
		DWORD bytes = 0;
	};

	TransferResult transferSome(HANDLE pipe, bool write, void* buffer, DWORD bytes,
		ULONGLONG deadline) noexcept
	{
		winutil::UniqueHandle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
		if (!event)
			return {GetLastError(), 0};
		OVERLAPPED overlapped = {};
		overlapped.hEvent = event.get();
		const BOOL started = write ? WriteFile(pipe, buffer, bytes, nullptr, &overlapped)
			: ReadFile(pipe, buffer, bytes, nullptr, &overlapped);
		if (!started && GetLastError() != ERROR_IO_PENDING)
			return {GetLastError(), 0};

		const ULONGLONG now = GetTickCount64();
		const DWORD waitMs = now >= deadline ? 0
			: static_cast<DWORD>((std::min<ULONGLONG>)(deadline - now, INFINITE - 1));
		const DWORD waited = WaitForSingleObject(event.get(), waitMs);
		DWORD transferred = 0;
		if (waited != WAIT_OBJECT_0)
		{
			const DWORD error = waited == WAIT_FAILED ? GetLastError() : ERROR_TIMEOUT;
			CancelIoEx(pipe, &overlapped);
			GetOverlappedResult(pipe, &overlapped, &transferred, TRUE);
			return {error, transferred};
		}
		if (!GetOverlappedResult(pipe, &overlapped, &transferred, FALSE))
			return {GetLastError(), transferred};
		return {ERROR_SUCCESS, transferred};
	}

	bool readHeader(HANDLE pipe, std::array<uint8_t, eapo::vst::editwire::frameHeaderBytes>& bytes,
		uint32_t idleTimeoutMs, uint32_t frameTimeoutMs, ULONGLONG& frameDeadline) noexcept
	{
		size_t offset = 0;
		ULONGLONG deadline = GetTickCount64() + idleTimeoutMs;
		bool began = false;
		while (offset < bytes.size())
		{
			TransferResult result = transferSome(pipe, false, bytes.data() + offset,
				static_cast<DWORD>(bytes.size() - offset), deadline);
			if (result.error != ERROR_SUCCESS || result.bytes == 0)
				return false;
			offset += result.bytes;
			if (!began)
			{
				began = true;
				frameDeadline = GetTickCount64() + frameTimeoutMs;
				deadline = frameDeadline;
			}
		}
		return true;
	}

	bool readExact(HANDLE pipe, std::span<uint8_t> bytes, ULONGLONG deadline) noexcept
	{
		size_t offset = 0;
		while (offset < bytes.size())
		{
			TransferResult result = transferSome(pipe, false, bytes.data() + offset,
				static_cast<DWORD>(bytes.size() - offset), deadline);
			if (result.error != ERROR_SUCCESS || result.bytes == 0)
				return false;
			offset += result.bytes;
		}
		return true;
	}

	bool writeExact(HANDLE pipe, std::span<const uint8_t> bytes, uint32_t timeoutMs) noexcept
	{
		size_t offset = 0;
		const ULONGLONG deadline = GetTickCount64() + timeoutMs;
		while (offset < bytes.size())
		{
			TransferResult result = transferSome(pipe, true,
				const_cast<uint8_t*>(bytes.data() + offset),
				static_cast<DWORD>(bytes.size() - offset), deadline);
			if (result.error != ERROR_SUCCESS || result.bytes == 0)
				return false;
			offset += result.bytes;
		}
		return true;
	}

	// DisconnectNamedPipe throws away reply bytes the client has not read yet,
	// and FlushFileBuffers would wait for them without a deadline. A client
	// reads its reply and then closes its end, so wait for that close, up to
	// the deadline, before disconnecting.
	void awaitClientClose(HANDLE pipe, uint32_t timeoutMs) noexcept
	{
		const ULONGLONG deadline = GetTickCount64() + timeoutMs;
		uint8_t discarded = 0;
		while (true)
		{
			const TransferResult result = transferSome(pipe, false, &discarded, 1, deadline);
			if (result.error != ERROR_SUCCESS || result.bytes == 0)
				return;
		}
	}

	std::u16string toWireText(std::wstring_view text, size_t limit = (std::numeric_limits<size_t>::max)())
	{
		static_assert(sizeof(wchar_t) == sizeof(char16_t));
		const size_t units = (std::min)(text.size(), limit);
		std::u16string result;
		result.reserve(units);
		for (size_t index = 0; index < units; ++index)
			result.push_back(static_cast<char16_t>(text[index]));
		return result;
	}

	std::wstring fromWireText(std::u16string_view text)
	{
		static_assert(sizeof(wchar_t) == sizeof(char16_t));
		std::wstring result;
		result.reserve(text.size());
		for (char16_t unit : text)
			result.push_back(static_cast<wchar_t>(unit));
		return result;
	}

	std::wstring fileNameOnly(std::wstring_view path)
	{
		const size_t separator = path.find_last_of(L"\\/");
		return std::wstring(separator == std::wstring_view::npos ? path : path.substr(separator + 1));
	}

	bool sendFrame(HANDLE pipe, ReplyStatus status, std::span<const uint8_t> payload,
		uint32_t timeoutMs) noexcept
	{
		const auto frame = eapo::vst::editwire::encodeFrame(static_cast<uint32_t>(status), payload);
		return frame && writeExact(pipe, *frame, timeoutMs);
	}

	bool sendFailure(HANDLE pipe, ReplyStatus status, std::wstring_view message,
		uint32_t timeoutMs) noexcept
	{
		const auto payload = eapo::vst::editwire::encodeFailure(
			toWireText(message, maxReplyStringUnits));
		return payload && sendFrame(pipe, status, *payload, timeoutMs);
	}

	class EditPlugin
	{
	public:
		explicit EditPlugin(const std::wstring& fileName) : fileName(fileName) {}
		~EditPlugin() { close(); }

		// Every call into the plug-in runs on the thread that shows editors,
		// with its guard there. Without a runner that is this thread.
		template<class Call>
		bool guarded(const wchar_t* step, const Call& call)
		{
			bool returned = false;
			const bool accepted = PluginUiThread::run([&] {
				if (panelFailed())
					return;
				const PluginCallResult result = pluginCallGuarded(call);
				if (result)
					returned = true;
				else
					abandon(step, result.exceptionCode);
			});
			return accepted && returned;
		}

		void logFault(const wchar_t* step, unsigned long exceptionCode) const
		{
			LogFStatic(L"VST edit host: %s raised 0x%08lX in %s", fileName.c_str(), exceptionCode, step);
		}

		void abandon(const wchar_t* step, unsigned long exceptionCode)
		{
			faultKey.record();
			logFault(step, exceptionCode);
			if (panel)
			{
				panel->abandon();
				panelFault.store(true, std::memory_order_release);
			}
			// audit #669 TD-119: never re-enter a faulted instance, even to
			// destroy it. A fault during a parameter flush can leave its mutex
			// locked. Reclaim the host's conversion buffers independently.
			leaveInstance();
		}

		bool close()
		{
			if (panelFailed())
			{
				reclaimAfterPanelFault();
				return true;
			}
			if (!closePanel())
				return false;
			bool released = true;
			return PluginUiThread::run([&] {
				if (!instance)
					return;
				released = instance->releasePlugin();
				instance.reset();
			}) && released;
		}

		// The panel's idle call or a window message faulted since the session
		// last looked, or a call did while the panel was open. From then on the
		// session answers PluginFailed.
		bool panelFailed() const noexcept { return panelFault.load(std::memory_order_acquire); }

		// The UI thread only closes the windows and raises panelFault, because
		// the session thread owns the instance. The rest of abandon() is here.
		void reclaimAfterPanelFault()
		{
			PluginUiThread::run([&] { dropAbandonedPanel(); });
			leaveInstance();
		}

		bool openPanel(PanelEnvironment& environment, double scale, PanelSize& size, HostPanel::Opening& opening)
		{
			PluginUiThread::run([&] {
				panel = std::make_unique<HostPanel>(environment, *instance,
					[this](const wchar_t* step, unsigned long exceptionCode) {
						faultKey.record();
						logFault(step, exceptionCode);
						panelFault.store(true, std::memory_order_release);
					});
			});
			if (!guarded(L"startEditing", [&] { opening = panel->open(scale, size); }))
				return false;
			if (opening != HostPanel::Opening::Opened)
				PluginUiThread::run([&] { panel.reset(); });
			return true;
		}

		// False when the plug-in faulted or could not be left.
		bool closePanel()
		{
			if (!panel)
				return true;
			const ULONGLONG deadline = GetTickCount64() + modalLoopEndMs;
			while (true)
			{
				bool waiting = false;
				bool closed = false;
				PluginUiThread::run([&] {
					const HostUiThread* uiThread = HostUiThread::current();
					// A menu or message box of the plug-in is up: its code is on
					// the stack below and returns into the editor.
					if (!panelFailed() && uiThread != nullptr && uiThread->insideNestedLoop())
					{
						if (GetTickCount64() < deadline)
						{
							panel->endModalLoops();
							waiting = true;
							return;
						}
						LogFStatic(L"VST edit host: %s stayed in a message loop, so its editor was abandoned",
							fileName.c_str());
						panel->abandon();
						panelFault.store(true, std::memory_order_release);
						dropAbandonedPanel();
						leaveInstance();
						return;
					}
					closed = guarded(L"stopEditing", [&] { panel->close(); });
					panel.reset();
				});
				if (!waiting)
					return closed;
				Sleep(panelCaptureIntervalMs);
			}
		}

		::vst::FaultKey faultKey;
		VSTPluginInstancePtr instance;
		std::shared_ptr<VSTPluginInstance::ProcessingWorkspace> workspace;
		// Used on the UI thread; the session thread only asks whether it exists.
		std::unique_ptr<HostPanel> panel;
	private:
		void dropAbandonedPanel() noexcept
		{
			// Inside a plug-in's message loop the panel's idle call can be on
			// the stack below, so the object stays for it, as the instance does.
			const HostUiThread* uiThread = HostUiThread::current();
			if (uiThread != nullptr && uiThread->insideNestedLoop())
				static_cast<void>(panel.release());
			else
				panel.reset();
		}

		void leaveInstance() noexcept
		{
			instance.release();
			if (workspace)
				*workspace = {};
		}

		const std::wstring& fileName;
		std::atomic<bool> panelFault{false};
	};

	class EditSession
	{
	public:
		EditSession(HANDLE pipe, const HostEditOptions& options, const std::atomic<bool>& serverStopping)
			: pipe(pipe), options_(options), serverStopping_(serverStopping), plugin(pluginFileName) {}

		bool awaitingHello() const { return !helloCompleted; }
		bool closing() const { return closeRequested; }
		void finish() { plugin.close(); }

		void dispatch(RequestKind kind, std::span<const uint8_t> payload)
		{
			try
			{
				if (plugin.panelFailed() && kind != RequestKind::Close)
				{
					plugin.reclaimAfterPanelFault();
					callFailed();
					return;
				}
				switch (kind)
				{
				case RequestKind::Hello: handleHello(payload); break;
				case RequestKind::EnableExtendedStatus:
					if (!helloCompleted || !payload.empty())
						sendFailure(pipe, ReplyStatus::BadRequest, L"Invalid status request.", options_.frameTimeoutMs);
					else if (sendFrame(pipe, ReplyStatus::Ok, {}, options_.frameTimeoutMs))
						extendedStatus = true;
					else
						closeRequested = true;
					break;
				case RequestKind::Open: handleOpen(payload); break;
				case RequestKind::List: handleList(payload); break;
				case RequestKind::Set: handleSet(payload); break;
				case RequestKind::Read: handleRead(payload); break;
				case RequestKind::Close: handleClose(payload); break;
				case RequestKind::PanelOpen: handlePanelOpen(payload); break;
				case RequestKind::PanelExchange: handlePanelExchange(payload); break;
				case RequestKind::PanelClose: handlePanelClose(payload); break;
				default:
					sendFailure(pipe, ReplyStatus::BadRequest, L"The request kind is unknown.", options_.frameTimeoutMs);
					break;
				}
			}
			catch (const std::exception& error)
			{
				LogFStatic(L"VST edit host: plug-in %s threw a C++ exception: %S",
					pluginFileName.empty() ? L"(not open)" : pluginFileName.c_str(), error.what());
				sendFailure(pipe, ReplyStatus::PluginFailed, L"The plug-in call failed.", options_.frameTimeoutMs);
			}
			catch (...)
			{
				LogFStatic(L"VST edit host: plug-in %s threw an exception of unknown type",
					pluginFileName.empty() ? L"(not open)" : pluginFileName.c_str());
				sendFailure(pipe, ReplyStatus::PluginFailed, L"The plug-in call failed.", options_.frameTimeoutMs);
			}
		}

	private:
		void callFailed()
		{
			sendFailure(pipe, ReplyStatus::PluginFailed, L"The plug-in call failed.", options_.frameTimeoutMs);
		}

		void handleHello(std::span<const uint8_t> payload)
		{
			const auto requestedVersion = eapo::vst::editwire::decodeHelloRequest(payload);
			if (!requestedVersion || helloCompleted)
			{
				sendFailure(pipe, ReplyStatus::BadRequest, L"The Hello request is malformed.", options_.frameTimeoutMs);
				return;
			}
			const auto reply = eapo::vst::editwire::encodeHelloReply();
			if (!reply || !sendFrame(pipe, ReplyStatus::Ok, *reply, options_.frameTimeoutMs))
				closeRequested = true;
			helloCompleted = *requestedVersion == eapo::vst::editwire::editProtocolVersion;
			if (!helloCompleted)
				closeRequested = true;
		}

		void handleOpen(std::span<const uint8_t> payload)
		{
			auto& instance = plugin.instance;
			if (!helloCompleted || instance)
			{
				sendFailure(pipe, ReplyStatus::BadRequest, L"The edit session cannot open another plug-in.", options_.frameTimeoutMs);
				return;
			}
			const auto request = eapo::vst::editwire::decodeOpenRequest(payload);
			if (!request || request->reserved != 0 || request->channels == 0 || request->channels > 1024
				|| !std::isfinite(request->sampleRate) || request->sampleRate <= 0.0
				|| request->sampleRate > (std::numeric_limits<float>::max)())
			{
				sendFailure(pipe, ReplyStatus::BadRequest, L"The Open request is malformed.", options_.frameTimeoutMs);
				return;
			}

			VSTPluginCommand candidateCommand = VSTPluginCommand::parse(fromWireText(request->parameters));
			pluginFileName = fileNameOnly(candidateCommand.libraryPath);
			if (!candidateCommand.valid || candidateCommand.libraryPath.empty())
			{
				sendFailure(pipe, ReplyStatus::BadRequest, L"The VSTPlugin command is invalid.", options_.frameTimeoutMs);
				return;
			}
			EditPlugin opening(pluginFileName);
			const auto file = ConfigFileReference::library(L"", candidateCommand.libraryPath, L"");
			opening.faultKey = ::vst::FaultKey(file.path, candidateCommand.chunkData, candidateCommand.paramMap);
			VSTPluginLibrary::LoadResult loaded;
			if (!file || opening.faultKey.quarantined() || !opening.guarded(L"load", [&] {
				loaded = VSTPluginLibrary::load(candidateCommand.libraryPath, &file.path);
			}) || !loaded.succeeded())
			{
				if (loaded.faulted)
					opening.faultKey.record();
				sendFailure(pipe, ReplyStatus::PluginFailed, L"The plug-in library could not be loaded.", options_.frameTimeoutMs);
				return;
			}
			auto& candidate = opening.instance;
			if (!opening.guarded(L"create", [&] {
				candidate = VSTPluginInstance::create(loaded.library, VSTPluginInstance::ProcessLevel::User, opening.faultKey);
			}) || !candidate)
			{
				sendFailure(pipe, ReplyStatus::PluginFailed, L"The plug-in instance could not be initialized.", options_.frameTimeoutMs);
				return;
			}
			VSTPluginInstance::NegotiationRequest negotiation;
			negotiation.channelCount = static_cast<int>(request->channels);
			negotiation.stereoInput = candidateCommand.stereoInput;
			if (candidateCommand.hasBusContract)
				negotiation.contract = candidateCommand.busContract;
			opening.workspace = std::make_shared<VSTPluginInstance::ProcessingWorkspace>();
			const ::vst::ProcessingSetup setup{static_cast<float>(request->sampleRate), editBlockFrames,
				VSTPluginInstance::InputWidth::Float, opening.workspace, [&] {
					return candidate->writeToEffect(candidateCommand.chunkData, candidateCommand.paramMap);
				}};
			::vst::BringUpResult result;
			if (!PluginUiThread::run([&] {
				result = ::vst::bringUpInstance(*candidate, {true, &negotiation, &setup});
			}))
			{
				callFailed();
				return;
			}
			if (!result)
			{
				using Step = ::vst::BringUpStep;
				const wchar_t* step = L"initialize";
				const wchar_t* message = L"The plug-in instance could not be initialized.";
				if (result.step == Step::Negotiate)
				{
					step = L"negotiate";
					message = L"The plug-in refused the requested channel layout.";
				}
				else if (result.step == Step::Prepare)
				{
					step = L"prepare";
					message = L"The plug-in could not prepare for editing.";
				}
				else if (result.step == Step::Restore)
				{
					step = L"restore";
					message = L"The plug-in refused its saved state.";
				}
				if (result.containedByInstance)
					opening.faultKey.record();
				if (result.containedByInstance && candidate->setupFault().result)
				{
					// Preserve the code the session's SEH guard reports for an
					// MSVC C++ throw (EH_EXCEPTION_NUMBER in ehdata_values.h).
					constexpr unsigned long cppExceptionCode = 0xE06D7363;
					opening.logFault(step, result.failure == ::vst::BringUpFailure::CppException
						? cppExceptionCode : result.exceptionCode);
				}
				sendFailure(pipe, ReplyStatus::PluginFailed, message, options_.frameTimeoutMs);
				return;
			}
			std::wstring name;
			if (!opening.guarded(L"getName", [&] { name = candidate->getName(); }))
			{
				callFailed();
				return;
			}
			const auto reply = eapo::vst::editwire::encodeOpenReply(
				toWireText(name, maxReplyStringUnits));
			if (!reply || !sendFrame(pipe, ReplyStatus::Ok, *reply, options_.frameTimeoutMs))
			{
				closeRequested = true;
				return;
			}
			command = std::move(candidateCommand);
			instance = std::move(candidate);
			plugin.faultKey = std::move(opening.faultKey);
			plugin.workspace = std::move(opening.workspace);
		}

		void handleList(std::span<const uint8_t> payload)
		{
			auto& instance = plugin.instance;
			if (!helloCompleted || !eapo::vst::editwire::decodeListRequest(payload))
			{
				sendFailure(pipe, ReplyStatus::BadRequest, L"The List request is malformed.", options_.frameTimeoutMs);
				return;
			}
			if (!instance)
			{
				sendFailure(pipe, ReplyStatus::NotOpen, L"No plug-in is open.", options_.frameTimeoutMs);
				return;
			}
			std::vector<VSTPluginInstance::ParameterInfo> listed;
			bool supported = false;
			if (!plugin.guarded(L"listParameters", [&] {
				supported = instance->listParameters(listed);
			}))
			{
				callFailed();
				return;
			}
			if (!supported)
			{
				sendFailure(pipe, ReplyStatus::Unsupported, L"The plug-in does not expose a parameter list.", options_.frameTimeoutMs);
				return;
			}
			std::vector<Parameter> replyParameters;
			replyParameters.reserve(listed.size());
			bool invalidValue = false;
			for (const auto& source : listed)
			{
				if (!std::isfinite(source.value) || source.value < 0.0 || source.value > 1.0)
				{
					invalidValue = true;
					break;
				}
				Parameter target;
				target.id = source.id;
				target.flags = (source.writable ? eapo::vst::editwire::parameterFlagWritable : 0u)
					| (source.readOnly ? eapo::vst::editwire::parameterFlagReadOnly : 0u)
					| (source.hidden ? eapo::vst::editwire::parameterFlagHidden : 0u);
				target.value = source.value;
				target.name = toWireText(source.name, maxReplyStringUnits);
				target.unit = toWireText(source.unit, maxReplyStringUnits);
				target.display = toWireText(source.display, maxReplyStringUnits);
				replyParameters.push_back(std::move(target));
			}
			if (invalidValue)
			{
				sendFailure(pipe, ReplyStatus::PluginFailed, L"The plug-in reported an invalid parameter value.", options_.frameTimeoutMs);
				return;
			}
			const auto reply = eapo::vst::editwire::encodeListReply(replyParameters);
			if (!reply)
				sendFailure(pipe, ReplyStatus::PluginFailed, L"The parameter list is too large.", options_.frameTimeoutMs);
			else if (!sendFrame(pipe, ReplyStatus::Ok, *reply, options_.frameTimeoutMs))
				closeRequested = true;
		}

		void handleSet(std::span<const uint8_t> payload)
		{
			auto& instance = plugin.instance;
			if (!helloCompleted)
			{
				sendFailure(pipe, ReplyStatus::BadRequest, L"Hello must complete before Set.", options_.frameTimeoutMs);
				return;
			}
			const auto request = eapo::vst::editwire::decodeSetRequest(payload);
			if (!request || !std::isfinite(request->value) || request->value < 0.0 || request->value > 1.0)
			{
				sendFailure(pipe, ReplyStatus::BadRequest, L"The Set request is malformed.", options_.frameTimeoutMs);
				return;
			}
			if (!instance)
			{
				sendFailure(pipe, ReplyStatus::NotOpen, L"No plug-in is open.", options_.frameTimeoutMs);
				return;
			}
			double actual = 0.0;
			std::wstring display;
			bool supported = false;
			if (!plugin.guarded(L"setParameter", [&] {
				supported = instance->setParameter(request->id, request->value, actual, display);
			}))
			{
				callFailed();
				return;
			}
			if (!supported)
			{
				sendFailure(pipe, ReplyStatus::Unsupported, L"The parameter is not writable.", options_.frameTimeoutMs);
				return;
			}
			if (!std::isfinite(actual) || actual < 0.0 || actual > 1.0)
			{
				sendFailure(pipe, ReplyStatus::PluginFailed, L"The plug-in reported an invalid parameter value.", options_.frameTimeoutMs);
				return;
			}
			SetReply setReply;
			setReply.value = actual;
			setReply.display = toWireText(display, maxReplyStringUnits);
			const auto reply = eapo::vst::editwire::encodeSetReply(setReply);
			if (!reply || !sendFrame(pipe, ReplyStatus::Ok, *reply, options_.frameTimeoutMs))
				closeRequested = true;
		}

		void handleRead(std::span<const uint8_t> payload)
		{
			auto& instance = plugin.instance;
			if (!helloCompleted || !eapo::vst::editwire::decodeReadRequest(payload))
			{
				sendFailure(pipe, ReplyStatus::BadRequest, L"The Read request is malformed.", options_.frameTimeoutMs);
				return;
			}
			if (!instance)
			{
				sendFailure(pipe, ReplyStatus::NotOpen, L"No plug-in is open.", options_.frameTimeoutMs);
				return;
			}
			bool read = false;
			if (!plugin.guarded(L"readFromEffect", [&] {
				read = instance->readFromEffect(command.chunkData, command.paramMap);
			}) || !read)
			{
				callFailed();
				return;
			}
			const auto reply = eapo::vst::editwire::encodeReadReply(toWireText(command.serialize()));
			if (!reply)
				sendFailure(pipe, ReplyStatus::PluginFailed, L"The plug-in state is too large.", options_.frameTimeoutMs);
			else if (!sendFrame(pipe, ReplyStatus::Ok, *reply, options_.frameTimeoutMs))
				closeRequested = true;
		}

		void handleClose(std::span<const uint8_t> payload)
		{
			if (!helloCompleted || !eapo::vst::editwire::decodeCloseRequest(payload))
				sendFailure(pipe, ReplyStatus::BadRequest, L"The Close request is malformed.", options_.frameTimeoutMs);
			else
			{
				if (!plugin.close())
				{
					callFailed();
					closeRequested = true;
					return;
				}
				const auto reply = eapo::vst::editwire::encodeCloseReply();
				if (reply)
					sendFrame(pipe, ReplyStatus::Ok, *reply, options_.frameTimeoutMs);
				closeRequested = true;
			}
		}

		// Answers the request when it cannot reach a panel.
		bool refusePanelRequest(bool decoded)
		{
			if (!helloCompleted)
				sendFailure(pipe, ReplyStatus::BadRequest, L"Hello must complete before a panel request.", options_.frameTimeoutMs);
			else if (options_.panels == nullptr)
				sendFailure(pipe, ReplyStatus::Unsupported, L"This host cannot show plug-in editors.", options_.frameTimeoutMs);
			else if (!decoded)
				sendFailure(pipe, ReplyStatus::BadRequest, L"The panel request is malformed.", options_.frameTimeoutMs);
			else if (!plugin.instance)
				sendFailure(pipe, ReplyStatus::NotOpen, L"No plug-in is open.", options_.frameTimeoutMs);
			else
				return false;
			return true;
		}

		bool refuseWithoutPanel(bool decoded)
		{
			if (refusePanelRequest(decoded))
				return true;
			if (plugin.panel)
				return false;
			sendFailure(pipe, ReplyStatus::NotOpen, L"No plug-in editor is open.", options_.frameTimeoutMs);
			return true;
		}

		void handlePanelOpen(std::span<const uint8_t> payload)
		{
			const auto request = eapo::vst::editwire::decodePanelOpenRequest(payload);
			if (refusePanelRequest(request.has_value()))
				return;
			if (plugin.panel)
			{
				sendFailure(pipe, ReplyStatus::BadRequest, L"The plug-in editor is already open.", options_.frameTimeoutMs);
				return;
			}
			PanelSize size;
			HostPanel::Opening opening = HostPanel::Opening::NoWindow;
			if (!plugin.openPanel(*options_.panels, request->scale, size, opening))
			{
				callFailed();
				return;
			}
			const wchar_t* refusal = nullptr;
			switch (opening)
			{
			case HostPanel::Opening::Opened: break;
			case HostPanel::Opening::NoEditor: refusal = L"The plug-in has no editor of its own."; break;
			case HostPanel::Opening::AnotherPanelOpen: refusal = L"Another plug-in editor is open."; break;
			case HostPanel::Opening::NoWindow: refusal = L"This host cannot show plug-in editors."; break;
			case HostPanel::Opening::TooLarge: refusal = L"The plug-in editor is too large to capture."; break;
			}
			if (refusal != nullptr)
			{
				const auto status = extendedStatus && opening == HostPanel::Opening::AnotherPanelOpen
					? ReplyStatus::EditorBusy : ReplyStatus::Unsupported;
				sendFailure(pipe, status, refusal, options_.frameTimeoutMs);
				return;
			}
			panelPainted = false;
			const auto reply = eapo::vst::editwire::encodePanelOpenReply(size);
			if (!reply || !sendFrame(pipe, ReplyStatus::Ok, *reply, options_.frameTimeoutMs))
				closeRequested = true;
		}

		void handlePanelExchange(std::span<const uint8_t> payload)
		{
			const auto request = eapo::vst::editwire::decodePanelExchangeRequest(payload);
			if (refuseWithoutPanel(request.has_value()))
				return;
			const ULONGLONG deadline = GetTickCount64() + request->waitMs;
			if (!request->inputs.empty() && !plugin.guarded(L"panel input", [&] { plugin.panel->deliver(request->inputs); }))
			{
				callFailed();
				return;
			}
			if (!panelPainted || !request->inputs.empty())
				awaitPanelPaint(panelPainted ? inputPaintMs : firstPaintMs);
			panelPainted = true;

			PanelExchangeReply exchanged;
			while (true)
			{
				bool captured = false;
				PluginUiThread::run([&] {
					if (plugin.panelFailed())
						return;
					plugin.panel->capture(request->knownFrame, exchanged);
					captured = true;
				});
				if (!captured)
				{
					callFailed();
					return;
				}
				const ULONGLONG now = GetTickCount64();
				if (!exchanged.pixels.empty() || now >= deadline || serverStopping_.load(std::memory_order_acquire))
					break;
				Sleep(static_cast<DWORD>((std::min<ULONGLONG>)(deadline - now, panelCaptureIntervalMs)));
			}
			const auto reply = eapo::vst::editwire::encodePanelExchangeReply(exchanged);
			if (!reply)
				sendFailure(pipe, ReplyStatus::PluginFailed, L"The editor picture is too large.", options_.frameTimeoutMs);
			else if (!sendFrame(pipe, ReplyStatus::Ok, *reply, options_.frameTimeoutMs))
				closeRequested = true;
		}

		// Posted messages are taken before input, and input before painting, so a
		// capture right after the input would still show the old picture. The
		// wait is on this thread; the UI thread keeps working.
		void awaitPanelPaint(ULONGLONG limitMs)
		{
			const ULONGLONG deadline = GetTickCount64() + limitMs;
			bool pending = true;
			while (pending && !serverStopping_.load(std::memory_order_acquire))
			{
				PluginUiThread::run([&] { pending = HostPanel::workPending(); });
				if (GetTickCount64() >= deadline)
					return;
				if (pending)
					Sleep(1);
			}
		}

		void handlePanelClose(std::span<const uint8_t> payload)
		{
			if (refuseWithoutPanel(eapo::vst::editwire::decodePanelCloseRequest(payload)))
				return;
			if (!plugin.closePanel())
			{
				callFailed();
				return;
			}
			const auto reply = eapo::vst::editwire::encodePanelCloseReply();
			if (!reply || !sendFrame(pipe, ReplyStatus::Ok, *reply, options_.frameTimeoutMs))
				closeRequested = true;
		}

		HANDLE pipe;
		const HostEditOptions& options_;
		const std::atomic<bool>& serverStopping_;
		VSTPluginCommand command;
		bool helloCompleted = false;
		bool extendedStatus = false;
		bool closeRequested = false;
		bool panelPainted = false;
		std::wstring pluginFileName;
		EditPlugin plugin;
	};

	class ActivityFinishScope
	{
	public:
		explicit ActivityFinishScope(HostActivity& activity) : activity_(activity) {}
		~ActivityFinishScope() { activity_.finished(); }
		ActivityFinishScope(const ActivityFinishScope&) = delete;
		ActivityFinishScope& operator=(const ActivityFinishScope&) = delete;
	private:
		HostActivity& activity_;
	};
}

struct HostEditServer::SessionControl
{
	explicit SessionControl(winutil::UniqueHandle value) : pipe(std::move(value)) {}
	std::mutex mutex;
	winutil::UniqueHandle pipe;
	std::atomic<bool> finished{false};
};

struct HostEditServer::Worker
{
	std::shared_ptr<SessionControl> control;
	std::thread thread;
};

HostEditServer::HostEditServer(HostEditOptions options, HostActivity& activity)
	: options_(std::move(options)), activity_(activity)
{
	if (options_.endpoint.empty())
		options_.endpoint = HostNames::defaultEndpoint();
	workers_.reserve(maxEditSessions);
}

HostEditServer::~HostEditServer()
{
	requestStop();
	stopAndJoinWorkers();
}

void HostEditServer::requestStop() noexcept
{
	stopping_.store(true, std::memory_order_release);
	std::lock_guard<std::mutex> workersLock(workersMutex_);
	for (const auto& worker : workers_)
	{
		std::lock_guard<std::mutex> pipeLock(worker->control->mutex);
		if (worker->control->pipe)
			CancelIoEx(worker->control->pipe.get(), nullptr);
	}
}

void HostEditServer::reapFinishedWorkers()
{
	std::lock_guard<std::mutex> lock(workersMutex_);
	for (auto it = workers_.begin(); it != workers_.end();)
	{
		if (!(*it)->control->finished.load(std::memory_order_acquire))
		{
			++it;
			continue;
		}
		if ((*it)->thread.joinable())
			(*it)->thread.join();
		it = workers_.erase(it);
	}
}

void HostEditServer::stopAndJoinWorkers() noexcept
{
	std::vector<std::unique_ptr<Worker>> workers;
	{
		std::lock_guard<std::mutex> lock(workersMutex_);
		workers.swap(workers_);
	}
	for (auto& worker : workers)
	{
		std::lock_guard<std::mutex> pipeLock(worker->control->mutex);
		if (worker->control->pipe)
			CancelIoEx(worker->control->pipe.get(), nullptr);
	}
	for (const auto& worker : workers)
	{
		if (worker->thread.joinable())
			worker->thread.join();
	}
}

void HostEditServer::serveSession(const std::shared_ptr<SessionControl>& control) noexcept
{
	ActivityFinishScope activityFinished(activity_);
	HANDLE pipe = INVALID_HANDLE_VALUE;
	{
		std::lock_guard<std::mutex> lock(control->mutex);
		pipe = control->pipe.get();
	}

	EditSession session(pipe, options_, stopping_);
	while (!stopping_.load(std::memory_order_acquire) && !session.closing())
	{
		std::array<uint8_t, eapo::vst::editwire::frameHeaderBytes> headerBytes{};
		ULONGLONG frameDeadline = 0;
		if (!readHeader(pipe, headerBytes, options_.idleTimeoutMs, options_.frameTimeoutMs, frameDeadline))
			break;
		const std::optional<FrameHeader> header = eapo::vst::editwire::decodeFrameHeader(headerBytes);
		// audit #669 TD-136: only Hello's uint32 version can precede the handshake.
		if (!header || (session.awaitingHello() && header->bytes > sizeof(uint32_t)))
		{
			sendFailure(pipe, ReplyStatus::BadRequest, L"The frame header is invalid or too large.", options_.frameTimeoutMs);
			break;
		}

		std::vector<uint8_t> payload;
		try
		{
			payload.resize(header->bytes);
		}
		catch (...)
		{
			sendFailure(pipe, ReplyStatus::BadRequest, L"The frame payload could not be allocated.", options_.frameTimeoutMs);
			break;
		}
		if (!payload.empty() && !readExact(pipe, payload, frameDeadline))
			break;

		session.dispatch(static_cast<RequestKind>(header->kindOrStatus), payload);
	}

	session.finish();
	// The last reply (Close, or a failure that ended the session) is still in
	// the pipe; a client that went away returns from this at once.
	if (!stopping_.load(std::memory_order_acquire))
		awaitClientClose(pipe, options_.frameTimeoutMs);
	{
		std::lock_guard<std::mutex> lock(control->mutex);
		if (control->pipe)
		{
			DisconnectNamedPipe(control->pipe.get());
			control->pipe.reset();
		}
	}
	activeSessions_.fetch_sub(1, std::memory_order_acq_rel);
	control->finished.store(true, std::memory_order_release);
}

int HostEditServer::run() noexcept
{
	const std::wstring pipeName = HostNames::pipe(options_.endpoint) + L".edit";
	winutil::pipes::PipeSecurity security(winutil::pipes::userOnlySddl(winutil::pipes::currentUserSid()));
	if (!security.valid())
	{
		LogFStatic(L"VST edit host: the pipe security descriptor could not be built (error %lu)", security.error());
		return 2;
	}
	const auto createInstance = [&](bool first) {
		winutil::UniqueHandle pipe(CreateNamedPipeW(pipeName.c_str(),
			PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
			PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, PIPE_UNLIMITED_INSTANCES,
			64 * 1024, 64 * 1024, 0, security.attributes()));
		if (!pipe)
		{
			const DWORD error = GetLastError();
			if (error == ERROR_ACCESS_DENIED)
				LogFStatic(L"VST edit host: another program already holds %s", pipeName.c_str());
			else
				LogFStatic(L"VST edit host: the pipe could not be created (error %lu)", error);
		}
		return pipe;
	};

	LogFStatic(L"VST edit host: listening on %s", pipeName.c_str());
	int result = 0;
	winutil::UniqueHandle next = createInstance(true);
	if (!next)
		return 2;
	while (!stopping_.load(std::memory_order_acquire))
	{
		reapFinishedWorkers();
		winutil::UniqueHandle pipe = std::move(next);
		winutil::UniqueHandle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
		if (!event)
		{
			result = 2;
			break;
		}
		OVERLAPPED overlapped = {};
		overlapped.hEvent = event.get();
		bool connected = ConnectNamedPipe(pipe.get(), &overlapped) != FALSE;
		const DWORD connectError = connected ? ERROR_SUCCESS : GetLastError();
		if (connectError == ERROR_PIPE_CONNECTED)
			connected = true;
		else if (!connected && connectError != ERROR_IO_PENDING)
			LogFStatic(L"VST edit host: the pipe could not accept a connection (error %lu)", connectError);

		DWORD transferred = 0;
		while (connectError == ERROR_IO_PENDING && !stopping_.load(std::memory_order_acquire))
		{
			const DWORD waited = WaitForSingleObject(event.get(), 250);
			if (waited == WAIT_OBJECT_0)
			{
				connected = GetOverlappedResult(pipe.get(), &overlapped, &transferred, FALSE) != FALSE;
				if (!connected)
					LogFStatic(L"VST edit host: a pipe connection failed (error %lu)", GetLastError());
				break;
			}
			if (waited == WAIT_FAILED)
			{
				result = 2;
				break;
			}
		}
		if (result != 0 || stopping_.load(std::memory_order_acquire))
		{
			if (!connected && connectError == ERROR_IO_PENDING)
			{
				CancelIoEx(pipe.get(), &overlapped);
				GetOverlappedResult(pipe.get(), &overlapped, &transferred, TRUE);
			}
			break;
		}

		// audit #669 TD-131: keep the name owned even if the client leaves
		// before ConnectNamedPipe or the worker closes its handle at once.
		next = createInstance(false);
		if (!next)
		{
			result = 2;
			break;
		}
		if (!connected)
			continue;
		std::wstring refusal;
		if (!winutil::pipes::allowHostPipeClient(pipe.get(), refusal))
		{
			if (!refusal.empty())
				LogFStatic(L"%s", refusal.c_str());
			DisconnectNamedPipe(pipe.get());
			continue;
		}

		if (activeSessions_.load(std::memory_order_acquire) >= maxEditSessions)
		{
			sendFailure(pipe.get(), ReplyStatus::BadRequest,
				L"The host already has four edit sessions.", options_.frameTimeoutMs);
			// This thread accepts the next connection, so the wait is short.
			awaitClientClose(pipe.get(), (std::min)(options_.frameTimeoutMs, 2000u));
			DisconnectNamedPipe(pipe.get());
			continue;
		}

		try
		{
			auto control = std::make_shared<SessionControl>(std::move(pipe));
			auto worker = std::make_unique<Worker>();
			worker->control = control;
			Worker* inserted = worker.get();
			{
				std::lock_guard<std::mutex> lock(workersMutex_);
				workers_.push_back(std::move(worker));
			}
			activeSessions_.fetch_add(1, std::memory_order_acq_rel);
			activity_.started();
			try
			{
				inserted->thread = std::thread([this, control] { serveSession(control); });
			}
			catch (...)
			{
				activity_.finished();
				activeSessions_.fetch_sub(1, std::memory_order_acq_rel);
				std::lock_guard<std::mutex> lock(workersMutex_);
				const auto entry = std::find_if(workers_.begin(), workers_.end(),
					[inserted](const std::unique_ptr<Worker>& value) { return value.get() == inserted; });
				if (entry != workers_.end())
					workers_.erase(entry);
				throw;
			}
		}
		catch (...)
		{
			LogFStatic(L"VST edit host: a session worker could not be started");
			result = 2;
			break;
		}
	}

	stopping_.store(true, std::memory_order_release);
	requestStop();
	stopAndJoinWorkers();
	LogFStatic(L"VST edit host: stopped");
	return result;
}
}
