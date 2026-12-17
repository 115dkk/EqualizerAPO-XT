/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "VstCardBackend.h"
#include "VSTPluginSession.h"
#include "VSTBusVerdict.h"
#include "Editor/helpers/VstPanelCall.h"
#include <algorithm>

namespace
{
class VstCardBackendWin final : public VstCardBackend
{
public:
	VstCardBackendWin(Row row, std::shared_ptr<VSTPluginLibrary> library,
		const std::wstring& chunk, const Parameters& parameters)
		: session(row == Row::Card ? VSTPluginSession::Row::Card : VSTPluginSession::Row::Legacy,
			std::move(library), chunk, parameters)
	{
		connect(&session, &VSTPluginSession::statusChanged, this, &VstCardBackend::statusChanged);
		connect(&session, &VSTPluginSession::loadFinished, this, &VstCardBackend::loadFinished);
		connect(&session, &VSTPluginSession::stateChanged, this, &VstCardBackend::stateChanged);
		connect(&session, &VSTPluginSession::embedStateChanged, this, &VstCardBackend::embedStateChanged);
		connect(&session, &VSTPluginSession::automated, this, &VstCardBackend::automated);
		connect(&session, &VSTPluginSession::sizeRequested, this, &VstCardBackend::sizeRequested);
		connect(&session, &VSTPluginSession::libraryPermissionWarningChanged, this, &VstCardBackend::libraryPermissionWarningChanged);
		connect(&session, &VSTPluginSession::chunkPermissionWarningChanged, this, &VstCardBackend::chunkPermissionWarningChanged);
	}
	QString libraryPath() const override { return QString::fromStdWString(session.library()->getLibPath()); }
	QString defaultPluginsDirectory() const override { return QString::fromStdWString(VSTPluginLibrary::getDefaultPluginPath()); }
	bool loaded() const override { return session.instance() != nullptr; }
	bool isVST3() const override { return session.library()->isVST3(); }
	QString pluginName() const override { return loaded() ? QString::fromStdWString(session.instance()->getName()) : QString(); }
	bool panelsAvailable() const override { return true; }
	const std::wstring& chunkData() const override { return session.chunkData(); }
	const Parameters& paramMap() const override { return session.paramMap(); }
	Status status() const override
	{
		const auto& value = session.status();
		return {value.text, value.critical, value.libraryMissing, value.loading};
	}
	bool embedded() const override { return session.embedded(); }
	bool autoApplyDialog() const override { return session.autoApplyDialog(); }
	void setAutoApplyDialog(bool value) override { session.setAutoApplyDialog(value); }
	void requestPlugin() override { session.requestPlugin(); }
	bool libraryDiffers(const QString& path) const override { return session.libraryDiffers(path); }
	void replaceLibrary(const QString& path) override { session.replaceLibrary(path); }
	void setEmbedHost(QWidget* host, std::function<void(bool)> showHost) override { session.setEmbedHost(host, std::move(showHost)); }
	void requestEmbed(bool enable) override { session.requestEmbed(enable); }
	bool embedPending() const override { return session.embedPending(); }
	bool requestPanel(QWidget* parent) override { return session.requestPanel(parent); }
	QString libraryPermissionWarning() const override { return session.libraryPermissionWarning(); }
	QString chunkPermissionWarning() override { return session.chunkPermissionWarning(); }
	const VSTPluginSession* windowsSession() const override { return &session; }
	void negotiate(VSTBusFacts& facts, const std::optional<VST3BusContract>& contract,
		const std::vector<std::wstring>& channelNames) override
	{
		auto* effect = session.instance();
		if (!effect || !facts.negotiates())
			return;
		VSTPluginInstance::NegotiationRequest request;
		request.contract = contract;
		request.channelNames = channelNames;
		request.channelCount = !channelNames.empty() ? static_cast<int>(channelNames.size())
			: std::max({2, effect->numInputs(), effect->numOutputs()});
		VSTPluginInstance::NegotiationResult result;
		facts.accepted = vstPanelCallGuarded([&] {
			result = effect->negotiate(request);
			return result.accepted;
		});
		if (facts.accepted && facts.anyAuto())
		{
			facts.negotiatedInput = result.inputLayout;
			facts.negotiatedOutput = result.outputLayout;
			facts.negotiatedInputChannels = result.inputs;
			facts.negotiatedOutputChannels = result.outputs;
		}
	}
private:
	VSTPluginSession session;
};
}

std::unique_ptr<VstCardBackend> makeVstCardBackend(VstCardBackend::Row row,
	std::shared_ptr<VSTPluginLibrary> library, const std::wstring& chunk, const VstCardBackend::Parameters& parameters)
{
	return std::make_unique<VstCardBackendWin>(row, std::move(library), chunk, parameters);
}

std::unique_ptr<VstCardBackend> makeVstCardBackend(VstCardBackend::Row row,
	const std::wstring& path, const std::wstring& chunk, const VstCardBackend::Parameters& parameters)
{
	return makeVstCardBackend(row, VSTPluginLibrary::getInstance(path), chunk, parameters);
}
