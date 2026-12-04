/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include "vst/winehost/EditBridgeReply.h"

#include <QString>

// Blocking calls into the processing service's Windows plug-in edit sessions
// (dev.eqapoxt.app.VstEditBridge). Worker threads only, never the GUI thread.
namespace androidvsthostedit
{
	eapo::vst::editbridge::BridgeReply open(const QString& library, const QString& body);
	eapo::vst::editbridge::BridgeReply list(quint64 handle);
	eapo::vst::editbridge::BridgeReply set(quint64 handle, quint32 id, double value);
	eapo::vst::editbridge::BridgeReply read(quint64 handle);
	void close(quint64 handle) noexcept;
}
