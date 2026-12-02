/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "EditorDeviceProvider.h"

// The editor consumes device facts only. Android has no per-endpoint APO
// installation and this provider never opens an audio stream.
AbstractAPOInfo::~AbstractAPOInfo() = default;

namespace
{
class SystemOutput final : public AbstractAPOInfo
{
public:
	Kind kind() const override { return Kind::Preview; }
	std::wstring getConnectionName() const override { return L""; }
	std::wstring getDeviceName() const override { return L"System output"; }
	std::wstring getDeviceGuid() const override { return L""; }
	std::wstring getDeviceString() const override { return getDeviceName(); }
	unsigned getChannelCount() const override { return 2; }
	unsigned getSampleRate() const override { return 48000; }
	unsigned long getChannelMask() const override { return 3; }
	bool isInput() const override { return false; }
	bool isInstalled() const override { return true; }
	bool hasChanges() const override { return false; }
	bool isDefaultDevice() const override { return true; }
	void install() override {}
	void uninstall() override {}
	void reinstall() override {}
};
}

std::vector<std::shared_ptr<AbstractAPOInfo>> EditorDeviceProvider::loadAllInfos(bool input)
{
	if (input)
		return {};
	return {std::make_shared<SystemOutput>()};
}
