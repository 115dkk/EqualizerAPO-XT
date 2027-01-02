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
#include "asio/HostPipe.h"
#include "asio/HostUiThread.h"
#include "filters/VSTPluginCommand.h"
#include "runtime/lifetime/ScopeExit.h"
#include "services/logging/Logging.h"
#include "services/security/ConfigFileReference.h"
#include "vst/FaultQuarantine.h"
#include "vst/PluginCallGuard.h"
#include "vst/PluginOpening.h"
#include "vst/PluginUiThread.h"
#include "vst/VSTPluginInstance.h"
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
	// HostEditClient allows 60 s for Open and PanelOpen. Keep the same
	// five seconds for the relay and reply as on a regular edit request.
	constexpr uint32_t openTimeoutMs = 55000;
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

	std::u16string replyText(std::wstring_view text)
	{
		return eapo::vst::editwire::wideToUtf16(text.substr(0, maxReplyStringUnits));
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
		const auto payload = eapo::vst::editwire::encodeFailure(replyText(message));
		return payload && sendFrame(pipe, status, *payload, timeoutMs);
	}

	class EditPlugin : public std::enable_shared_from_this<EditPlugin>
	{
	public:
		EditPlugin(const std::wstring& fileName, HostUiThread* ui, ULONGLONG deadline)
			: deadline(deadline), fileName(fileName), ui(ui) {}

		// audit #711 TD-215: a plug-in can block the UI thread past the request
		// deadline (aBlockedInputLosesOnlyItsSession). Only owned inputs and
		// results may cross this boundary.
		template<class Call>
		auto onUi(Call call, const wchar_t* step = nullptr)
		{
			using Result = std::optional<decltype(call(*this))>;
			auto answer = std::make_shared<Result>();
			auto work = [self = shared_from_this(), answer, step, call = std::move(call)] {
				if (!step)
				{
					answer->emplace(call(*self));
					return;
				}
				if (self->panelFailed())
					return;
				const auto result = pluginCallGuarded([&] { answer->emplace(call(*self)); });
				if (!result)
					self->abandon(step, result.exceptionCode);
			};
			if (ui == nullptr)
			{
				PluginUiThread::run(work);
				return std::move(*answer);
			}
			const auto status = ui->call(work, deadline, [self = shared_from_this()](bool started) {
				if (!started && !self->panel)
					return;
				if (self->panel)
				{
					self->panel->abandon();
					self->dropAbandonedPanel();
				}
				self->leaveInstance();
			});
			if (status != HostUiThread::CallResult::Completed)
			{
				timedOut = true;
				if (status == HostUiThread::CallResult::ExpiredWhileRunning)
				{
					faultKey.record();
					LogFStatic(L"VST edit host: %s did not finish on the UI thread before the request deadline",
						fileName.c_str());
				}
				else
					LogFStatic(L"VST edit host: UI work for %s did not start", fileName.c_str());
				return Result{};
			}
			return std::move(*answer);
		}

		template<class Call>
		auto guarded(const wchar_t* step, Call call)
		{
			return onUi(std::move(call), step);
		}

		bool close()
		{
			if (timedOut)
				return false;
			if (!instance && !panel)
				return true;
			if (panelFailed())
			{
				reclaimAfterPanelFault();
				return true;
			}
			if (!closePanel())
				return false;
			return onUi([](EditPlugin& plugin) {
				const bool released = plugin.instance->releasePlugin();
				plugin.instance.reset();
				return released;
			}).value_or(false);
		}

		void reclaimAfterPanelFault()
		{
			if (timedOut || (!panel && !instance))
				return;
			onUi([](EditPlugin& plugin) {
				plugin.dropAbandonedPanel();
				plugin.leaveInstance();
				return true;
			});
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
			// destroy it. Reclaim the host's conversion buffers independently.
			leaveInstance();
		}

		bool panelFailed() const noexcept { return panelFault.load(std::memory_order_acquire); }

		struct PanelOpening
		{
			PanelSize size;
			HostPanel::Opening status = HostPanel::Opening::NoWindow;
		};

		std::optional<PanelOpening> openPanel(PanelEnvironment* environment, double scale)
		{
			if (!onUi([environment](EditPlugin& plugin) {
				plugin.panel = std::make_unique<HostPanel>(*environment, *plugin.instance,
					[&plugin](const wchar_t* step, unsigned long exceptionCode) {
						plugin.faultKey.record();
						plugin.logFault(step, exceptionCode);
						plugin.panelFault.store(true, std::memory_order_release);
					});
				return true;
			}))
				return {};
			auto opening = guarded(L"startEditing", [scale](EditPlugin& plugin) {
				PanelOpening opened;
				opened.status = plugin.panel->open(scale, opened.size);
				return opened;
			});
			if (opening && opening->status != HostPanel::Opening::Opened &&
				!onUi([](EditPlugin& plugin) { plugin.panel.reset(); return true; }))
				return {};
			return opening;
		}

		bool closePanel()
		{
			if (!panel)
				return true;
			const ULONGLONG modalDeadline = GetTickCount64() + modalLoopEndMs;
			enum class Closing { Waiting, Closed, Failed };
			while (true)
			{
				const auto status = onUi([modalDeadline](EditPlugin& plugin) {
					const HostUiThread* uiThread = HostUiThread::current();
					// A menu or message box of the plug-in is up: its code is on
					// the stack below and returns into the editor.
					if (!plugin.panelFailed() && uiThread != nullptr && uiThread->insideNestedLoop())
					{
						if (GetTickCount64() < modalDeadline)
						{
							plugin.panel->endModalLoops();
							return Closing::Waiting;
						}
						LogFStatic(L"VST edit host: %s stayed in a message loop, so its editor was abandoned",
							plugin.fileName.c_str());
						plugin.panel->abandon();
						plugin.panelFault.store(true, std::memory_order_release);
						plugin.dropAbandonedPanel();
						plugin.leaveInstance();
						return Closing::Failed;
					}
					const bool closed = plugin.guarded(L"stopEditing", [](EditPlugin& target) {
						target.panel->close();
						return true;
					}).value_or(false);
					plugin.panel.reset();
					return closed ? Closing::Closed : Closing::Failed;
				});
				if (status != Closing::Waiting)
					return status == Closing::Closed;
				Sleep(panelCaptureIntervalMs);
			}
		}

		ULONGLONG deadline;
		bool timedOut = false;
		VSTPluginCommand command;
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

		const std::wstring fileName;
		HostUiThread* ui;
		std::atomic<bool> panelFault{false};
	};

	class EditSession
	{
	public:
		EditSession(HANDLE pipe, const HostEditOptions& options, const std::atomic<bool>& serverStopping)
			: pipe(pipe), options_(options), serverStopping_(serverStopping) {}

		bool awaitingHello() const { return !helloCompleted; }
		bool closing() const { return closeRequested; }
		void finish()
		{
			if (plugin)
			{
				plugin->deadline = GetTickCount64() + options_.frameTimeoutMs;
				plugin->close();
			}
		}

		void dispatch(RequestKind kind, std::span<const uint8_t> payload, ULONGLONG frameDeadline)
		{
			try
			{
				// A plug-in that ran out of time belongs to the UI thread alone. The
				// client still closes its session and waits for the answer.
				if (plugin && plugin->timedOut)
					plugin.reset();
				if (kind == RequestKind::Open || kind == RequestKind::PanelOpen)
					frameDeadline = frameDeadline - options_.frameTimeoutMs + openTimeoutMs;
				if (plugin)
					plugin->deadline = frameDeadline;
				if (plugin && plugin->panelFailed() && kind != RequestKind::Close)
				{
					plugin->reclaimAfterPanelFault();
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
				case RequestKind::Open: handleOpen(payload, frameDeadline); break;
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
				hostFailed(kind, error.what());
			}
			catch (...)
			{
				hostFailed(kind, "unknown exception");
			}
		}

	private:
		static bool closePlugin(const std::shared_ptr<EditPlugin>& target)
		{
			return !target || target->close();
		}

		void hostFailed(RequestKind kind, const char* reason)
		{
			LogFStatic(L"VST edit host: the host failed while handling request %u: %S",
				static_cast<unsigned>(kind), reason);
			sendFailure(pipe, extendedStatus ? ReplyStatus::HostFailed : ReplyStatus::PluginFailed,
				L"The edit host could not process the request.", options_.frameTimeoutMs);
		}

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

		void handleOpen(std::span<const uint8_t> payload, ULONGLONG frameDeadline)
		{
			if (!helloCompleted || (plugin && plugin->instance))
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

			VSTPluginCommand candidateCommand = VSTPluginCommand::parse(eapo::vst::editwire::utf16ToWide(request->parameters));
			const auto pluginFileName = fileNameOnly(candidateCommand.libraryPath);
			if (!candidateCommand.valid || candidateCommand.libraryPath.empty())
			{
				sendFailure(pipe, ReplyStatus::BadRequest, L"The VSTPlugin command is invalid.", options_.frameTimeoutMs);
				return;
			}
			auto opening = std::make_shared<EditPlugin>(pluginFileName, options_.uiThread, frameDeadline);
			SCOPE_EXIT { closePlugin(opening); };
			opening->command = std::move(candidateCommand);
			const auto& command = opening->command;
			const auto file = std::make_shared<ConfigFileReference::Target>(
				ConfigFileReference::library(L"", command.libraryPath, L""));
			opening->faultKey = ::vst::FaultKey(file->path, command.chunkData, command.paramMap);
			std::optional<::vst::PluginLoad> loaded;
			if (*file)
				loaded = opening->onUi([file](EditPlugin& target) {
					return ::vst::loadPlugin(target.command.libraryPath, file->path,
						{target.command.chunkData, target.command.paramMap});
				});
			if (!loaded || !loaded->succeeded())
			{
				sendFailure(pipe, ReplyStatus::PluginFailed, L"The plug-in library could not be loaded.", options_.frameTimeoutMs);
				return;
			}
			const auto broughtUp = opening->onUi([library = loaded->library, channels = request->channels,
				rate = request->sampleRate](EditPlugin& target) {
				VSTPluginInstance::NegotiationRequest negotiation;
				negotiation.channelCount = static_cast<int>(channels);
				negotiation.stereoInput = target.command.stereoInput;
				if (target.command.hasBusContract)
					negotiation.contract = target.command.busContract;
				target.workspace = std::make_shared<VSTPluginInstance::ProcessingWorkspace>();
				const ::vst::ProcessingSetup setup{static_cast<float>(rate), editBlockFrames,
					VSTPluginInstance::InputWidth::Float, target.workspace, [&target](VSTPluginInstance& restored) {
						return restored.writeToEffect(target.command.chunkData, target.command.paramMap);
					}};
				auto opened = ::vst::openInstance(library, target.faultKey, VSTPluginInstance::ProcessLevel::User,
					{true, &negotiation, &setup});
				target.instance = std::move(opened.instance);
				return opened.result;
			});
			if (!broughtUp)
			{
				callFailed();
				return;
			}
			const auto& result = *broughtUp;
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
				if (result.containedByInstance && opening->instance->setupFault().result)
				{
					// Preserve the code the session's SEH guard reports for an
					// MSVC C++ throw (EH_EXCEPTION_NUMBER in ehdata_values.h).
					constexpr unsigned long cppExceptionCode = 0xE06D7363;
					opening->logFault(step, result.failure == ::vst::BringUpFailure::CppException
						? cppExceptionCode : result.exceptionCode);
				}
				sendFailure(pipe, ReplyStatus::PluginFailed, message, options_.frameTimeoutMs);
				return;
			}
			const auto name = opening->guarded(L"getName", [](EditPlugin& target) { return target.instance->getName(); });
			if (!name)
			{
				callFailed();
				return;
			}
			const auto reply = eapo::vst::editwire::encodeOpenReply(replyText(*name));
			if (!reply || !sendFrame(pipe, ReplyStatus::Ok, *reply, options_.frameTimeoutMs))
			{
				closeRequested = true;
				return;
			}
			plugin = std::move(opening);
		}

		void handleList(std::span<const uint8_t> payload)
		{
			if (!helloCompleted || !eapo::vst::editwire::decodeListRequest(payload))
			{
				sendFailure(pipe, ReplyStatus::BadRequest, L"The List request is malformed.", options_.frameTimeoutMs);
				return;
			}
			if (!plugin || !plugin->instance)
			{
				sendFailure(pipe, ReplyStatus::NotOpen, L"No plug-in is open.", options_.frameTimeoutMs);
				return;
			}
			const auto result = plugin->guarded(L"listParameters", [](EditPlugin& target) {
				std::vector<VSTPluginInstance::ParameterInfo> listed;
				const bool supported = target.instance->listParameters(listed);
				return std::pair(supported, std::move(listed));
			});
			if (!result)
			{
				callFailed();
				return;
			}
			const auto& [supported, listed] = *result;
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
				target.name = replyText(source.name);
				target.unit = replyText(source.unit);
				target.display = replyText(source.display);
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
			if (!plugin || !plugin->instance)
			{
				sendFailure(pipe, ReplyStatus::NotOpen, L"No plug-in is open.", options_.frameTimeoutMs);
				return;
			}
			struct Changed
			{
				double actual = 0.0;
				std::wstring display;
				bool supported = false;
			};
			const auto result = plugin->guarded(L"setParameter", [request](EditPlugin& target) {
				Changed changed;
				changed.supported = target.instance->setParameter(request->id, request->value, changed.actual, changed.display);
				return changed;
			});
			if (!result)
			{
				callFailed();
				return;
			}
			const auto& [actual, display, supported] = *result;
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
			setReply.display = replyText(display);
			const auto reply = eapo::vst::editwire::encodeSetReply(setReply);
			if (!reply || !sendFrame(pipe, ReplyStatus::Ok, *reply, options_.frameTimeoutMs))
				closeRequested = true;
		}

		void handleRead(std::span<const uint8_t> payload)
		{
			if (!helloCompleted || !eapo::vst::editwire::decodeReadRequest(payload))
			{
				sendFailure(pipe, ReplyStatus::BadRequest, L"The Read request is malformed.", options_.frameTimeoutMs);
				return;
			}
			if (!plugin || !plugin->instance)
			{
				sendFailure(pipe, ReplyStatus::NotOpen, L"No plug-in is open.", options_.frameTimeoutMs);
				return;
			}
			if (!plugin->guarded(L"readFromEffect", [](EditPlugin& target) {
				return target.instance->readFromEffect(target.command.chunkData, target.command.paramMap);
			}).value_or(false))
			{
				callFailed();
				return;
			}
			const auto reply = eapo::vst::editwire::encodeReadReply(
				eapo::vst::editwire::wideToUtf16(plugin->command.serialize()));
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
				if (!closePlugin(plugin))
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
			else if (!plugin || !plugin->instance)
				sendFailure(pipe, ReplyStatus::NotOpen, L"No plug-in is open.", options_.frameTimeoutMs);
			else
				return false;
			return true;
		}

		bool refuseWithoutPanel(bool decoded)
		{
			if (refusePanelRequest(decoded))
				return true;
			if (plugin->panel)
				return false;
			sendFailure(pipe, ReplyStatus::NotOpen, L"No plug-in editor is open.", options_.frameTimeoutMs);
			return true;
		}

		void handlePanelOpen(std::span<const uint8_t> payload)
		{
			const auto request = eapo::vst::editwire::decodePanelOpenRequest(payload);
			if (refusePanelRequest(request.has_value()))
				return;
			if (plugin->panel)
			{
				sendFailure(pipe, ReplyStatus::BadRequest, L"The plug-in editor is already open.", options_.frameTimeoutMs);
				return;
			}
			const auto opened = plugin->openPanel(options_.panels, request->scale);
			if (!opened)
			{
				callFailed();
				return;
			}
			const wchar_t* refusal = nullptr;
			const auto opening = opened->status;
			switch (opening)
			{
			case HostPanel::Opening::Opened: break;
			case HostPanel::Opening::NoEditor: refusal = L"The plug-in has no editor of its own."; break;
			case HostPanel::Opening::AnotherPanelOpen: refusal = L"Another plug-in editor is open."; break;
			case HostPanel::Opening::NoWindow: refusal = L"This host cannot show plug-in editors."; break;
			}
			if (refusal != nullptr)
			{
				const auto status = extendedStatus && opening == HostPanel::Opening::AnotherPanelOpen
					? ReplyStatus::EditorBusy : ReplyStatus::Unsupported;
				sendFailure(pipe, status, refusal, options_.frameTimeoutMs);
				return;
			}
			panelPainted = false;
			const auto reply = eapo::vst::editwire::encodePanelOpenReply(opened->size);
			if (!reply || !sendFrame(pipe, ReplyStatus::Ok, *reply, options_.frameTimeoutMs))
				closeRequested = true;
		}

		void handlePanelExchange(std::span<const uint8_t> payload)
		{
			const auto request = eapo::vst::editwire::decodePanelExchangeRequest(payload);
			if (refuseWithoutPanel(request.has_value()))
				return;
			const ULONGLONG deadline = GetTickCount64() + request->waitMs;
			if (!request->inputs.empty() && !plugin->guarded(L"panel input", [inputs = request->inputs](EditPlugin& target) {
				target.panel->deliver(inputs);
				return true;
			}))
			{
				callFailed();
				return;
			}
			if ((!panelPainted || !request->inputs.empty()) && !awaitPanelPaint(panelPainted ? inputPaintMs : firstPaintMs))
			{
				callFailed();
				return;
			}
			panelPainted = true;

			std::optional<PanelExchangeReply> exchanged;
			while (true)
			{
				exchanged = plugin->onUi([knownFrame = request->knownFrame](EditPlugin& target) {
					PanelExchangeReply picture;
					if (!target.panelFailed())
						target.panel->capture(knownFrame, picture);
					return picture;
				});
				if (!exchanged || plugin->panelFailed())
				{
					callFailed();
					return;
				}
				const ULONGLONG now = GetTickCount64();
				if (!exchanged->pixels.empty() || now >= deadline || serverStopping_.load(std::memory_order_acquire))
					break;
				Sleep(static_cast<DWORD>((std::min<ULONGLONG>)(deadline - now, panelCaptureIntervalMs)));
			}
			const auto reply = eapo::vst::editwire::encodePanelExchangeReply(*exchanged);
			if (!reply)
				sendFailure(pipe, ReplyStatus::PluginFailed, L"The editor picture is too large.", options_.frameTimeoutMs);
			else if (!sendFrame(pipe, ReplyStatus::Ok, *reply, options_.frameTimeoutMs))
				closeRequested = true;
		}

		// Posted messages are taken before input, and input before painting, so a
		// capture right after the input would still show the old picture. The
		// wait is on this thread; the UI thread keeps working.
		bool awaitPanelPaint(ULONGLONG limitMs)
		{
			const ULONGLONG deadline = GetTickCount64() + limitMs;
			while (!serverStopping_.load(std::memory_order_acquire))
			{
				const auto pending = plugin->onUi([](EditPlugin&) { return HostPanel::workPending(); });
				if (!pending)
					return false;
				if (!*pending || GetTickCount64() >= deadline)
					break;
				Sleep(1);
			}
			return true;
		}

		void handlePanelClose(std::span<const uint8_t> payload)
		{
			if (refuseWithoutPanel(eapo::vst::editwire::decodePanelCloseRequest(payload)))
				return;
			if (!plugin->closePanel())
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
		bool helloCompleted = false;
		bool extendedStatus = false;
		bool closeRequested = false;
		bool panelPainted = false;
		std::shared_ptr<EditPlugin> plugin;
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

		session.dispatch(static_cast<RequestKind>(header->kindOrStatus), payload, frameDeadline);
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
	LogFStatic(L"VST edit host: listening on %s", pipeName.c_str());
	const int result = serveHostPipe(HostPipe::Edit, pipeName, stopping_, [this](winutil::UniqueHandle& pipe) {
		reapFinishedWorkers();
		if (activeSessions_.load(std::memory_order_acquire) >= maxEditSessions)
		{
			sendFailure(pipe.get(), ReplyStatus::BadRequest,
				L"The host already has four edit sessions.", options_.frameTimeoutMs);
			// This thread accepts the next connection, so the wait is short.
			awaitClientClose(pipe.get(), (std::min)(options_.frameTimeoutMs, 2000u));
			return true;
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
			return false;
		}
		return true;
	});

	stopping_.store(true, std::memory_order_release);
	requestStop();
	stopAndJoinWorkers();
	LogFStatic(L"VST edit host: stopped");
	return result;
}
}
