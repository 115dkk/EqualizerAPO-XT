/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include "vst/winehost/EditBridgeReply.h"

#include <QString>
#include <span>

// Blocking calls into the processing service's Windows plug-in edit sessions
// (dev.eqapoxt.app.VstEditBridge). Worker threads only, never the GUI thread.
namespace androidvsthostedit
{
	eapo::vst::editbridge::BridgeReply open(const QString& library, const QString& body);
	eapo::vst::editbridge::BridgeReply list(quint64 handle);
	eapo::vst::editbridge::BridgeReply set(quint64 handle, quint32 id, double value);
	eapo::vst::editbridge::BridgeReply read(quint64 handle);
	void close(quint64 handle) noexcept;

	// The plug-in's own editor. An Ok payload is an editwire PanelOpen reply for
	// panelOpen and an editbridge::PanelUpdate for panelExchange, whose request
	// is an encoded editwire::PanelExchangeRequest.
	struct PanelExchange
	{
		eapo::vst::editbridge::BridgeReply reply;
		// The canvas both processes map, or empty when the reply is not Ok. The
		// next exchange writes into it; it is unmapped by panelClose, by close
		// and by another panelOpen for the handle.
		std::span<const uint8_t> picture;
	};
	eapo::vst::editbridge::BridgeReply panelOpen(quint64 handle, double scale);
	PanelExchange panelExchange(quint64 handle, std::span<const uint8_t> request);
	void panelClose(quint64 handle) noexcept;
}
