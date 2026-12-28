/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "vst/winehost/EditWire.h"

namespace eapo::vst::winehost
{
struct Locations;

struct HostEditError : std::runtime_error
{
	HostEditError(editwire::ReplyStatus status, const std::string& message);
	editwire::ReplyStatus status;
};

// The relay, its pipe or the reply framing failed (a timeout, an exit, a malformed frame).
// The session is over: this client answers every later call with the same kind of error.
struct HostEditTransportError : HostEditError
{
	explicit HostEditTransportError(const std::string& message);
};

// One edit session with the shared engine host. Not thread-safe: one caller at a time.
class HostEditClient
{
public:
	// Limits on waiting for the relay once it runs: each request is written and its whole
	// reply read within the budget. Starting the shared runtime and the relay comes first
	// and keeps Runtime's own limits (the wineserver wait, for one).
	struct Timeouts
	{
		unsigned startupMs = 30000;
		unsigned openMs = 60000;
		unsigned callMs = 15000;
	};

	explicit HostEditClient(const Locations& locations);
	HostEditClient(const Locations& locations, const Timeouts& timeouts);
	~HostEditClient();
	HostEditClient(const HostEditClient&) = delete;
	HostEditClient& operator=(const HostEditClient&) = delete;

	std::u16string open(const std::wstring& libraryPath, const std::wstring& body,
		double sampleRate, uint32_t channels);
	std::vector<editwire::Parameter> list();
	editwire::SetReply set(uint32_t id, double normalized);
	std::u16string read();
	// The plug-in's own editor (EditWire.h). A host without panel support answers
	// panelOpen with BadRequest or Unsupported and keeps the session.
	editwire::PanelSize panelOpen(double scale);
	editwire::PanelExchangeReply panelExchange(const editwire::PanelExchangeRequest& exchange);
	void panelClose();
	void close() noexcept;

private:
	class Impl;
	std::unique_ptr<Impl> impl;
};
}
