/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "asio/HostPanel.h"

// Makes the display functions Wine leaves out usable for plug-in editors. Once
// per process, under Wine only, on the UI thread and before a plug-in loads.
void prepareWineDisplay() noexcept;

// Moves the cursor, sends system-wide input and takes the foreground. Only a
// host under Wine may use it: there the desktop holds this process's windows
// and nobody else's.
class WinePanelEnvironment final : public eapo::asio::PanelEnvironment
{
public:
	Placement placement() const override { return {}; }
	void show(HWND panel) override;
	void deliver(HWND panel, const eapo::vst::editwire::PanelInput& input, POINT screen) override;
};
