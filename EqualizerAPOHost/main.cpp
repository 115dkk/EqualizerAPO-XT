/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	EqualizerAPOHost.exe: the engine host for ASIO streams and independent VST
	parameter-edit sessions. One process serves each session endpoint, started on
	demand by the first wrapper that needs it. HostControlServer owns the stream
	control protocol and idle lifetime, StreamHost maps each requested ring, and
	HostEditServer serves the endpoint's .edit pipe. This file parses the process
	arguments and assembles those parts.
*/

#include <optional>
#include <thread>

#include "EqualizerAPOHost/Keepalive.h"
#include "EqualizerAPOHost/WinePanelEnvironment.h"
#include "asio/HostControlServer.h"
#include "asio/HostEditServer.h"
#include "asio/HostLaunch.h"
#include "asio/HostUiThread.h"
#include "asio/StreamHost.h"
#include "platform/windows/NamedPipeSecurity.h"
#include "services/logging/Logging.h"
#include "services/diagnostics/CrashHandler.h"
#include "services/registry/WindowsRegistry.h"
#include "vst/PluginResidency.h"
#include "vst/PluginUiThread.h"

// After windows.h (through the ring header): shellapi.h needs its types.
#include <shellapi.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
	CrashHandler::install(L"EqualizerAPOHost");
	PluginResidency::keepLoadedForProcessLifetime(true);
	Logging::useUserFile(L"EqualizerAPOHost.log", Logging::Rotation::Keep, false, false, false);

	int argc = 0;
	wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	const eapo::asio::HostLaunch::Arguments arguments = eapo::asio::HostLaunch::parseCommandLine(argc, argv);
	if (argv != nullptr)
		LocalFree(argv);

	winutil::UniqueHandle owner(CreateMutexW(nullptr, TRUE, eapo::asio::HostNames::owner(arguments.endpoint).c_str()));
	if (!owner)
		return 2;
	if (GetLastError() == ERROR_ALREADY_EXISTS)
		return 0;

	// Plug-ins built on JUCE bind to the thread of their module's first
	// instance. This process holds audio and edit instances of the same module,
	// so both have to be initialized on the thread that shows the editor: the
	// runner is in place before any stream can open.
	eapo::asio::HostUiThread uiThread;
	eapo::asio::HostUiThread* editUi = nullptr;
	if (arguments.editPipe)
	{
		if (uiThread.start())
		{
			if (winutil::pipes::hostRunsUnderWine())
			{
				uiThread.post([] { prepareWineDisplay(); });
				// Streams load plug-in modules on threads of their own, so wait.
				uiThread.call([] {});
			}
			PluginUiThread::setRunner(&uiThread);
			editUi = &uiThread;
		}
		else
			LogFStatic(L"Engine host: the plug-in UI thread could not be started");
	}

	eapo::asio::HostActivity activity;
	eapo::asio::StreamHost streams(activity, systemRegistry());
	eapo::asio::HostControlOptions controlOptions;
	controlOptions.endpoint = arguments.endpoint;
	controlOptions.lingerMs = arguments.lingerMs;
	controlOptions.resident = arguments.resident;
	eapo::asio::HostControlServer server(controlOptions, activity,
		// HostControlServer calls this handler inside catch (...) and answers
		// the client with a failure reply.
		[&streams](eapo::asio::HostOpenRequest request) {return streams.open(request);});
	if (winutil::pipes::hostRunsUnderWine())
		LogFStatic(L"Engine host: running under Wine, skipping pipe client integrity checks");
	WinePanelEnvironment winePanels;
	std::optional<eapo::asio::HostEditServer> editServer;
	std::jthread editThread;
	if (arguments.editPipe)
	{
		eapo::asio::HostEditOptions editOptions;
		editOptions.endpoint = arguments.endpoint;
		editOptions.uiThread = editUi;
		if (winutil::pipes::hostRunsUnderWine())
			editOptions.panels = &winePanels;
		editServer.emplace(editOptions, activity);
		editThread = std::jthread([&editServer] { editServer->run(); });
	}

	int result;
	{
		// Every host keeps receiving endpoints awake, even when started by a DAW.
		// Held for its lifetime only; scope exit stops and joins the supervisor.
		// cppcheck-suppress unreadVariable
		std::jthread keepalive = startKeepalive(activity);
		result = server.run();
	}
	if (editServer)
	{
		editServer->requestStop();
		editThread.join();
	}
	streams.stop();
	PluginUiThread::setRunner(nullptr);
	uiThread.stop();
	ReleaseMutex(owner.get());
	return result;
}
