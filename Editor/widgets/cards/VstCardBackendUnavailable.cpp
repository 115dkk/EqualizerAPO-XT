/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "VstCardBackend.h"
#include <QDir>
#include <QStandardPaths>
#ifdef EAPO_HOST_PREVIEW
#include "Editor/preview/PhoneShotsVst.h"
#endif

namespace
{
class VstCardBackendUnavailable final : public VstCardBackend
{
public:
	VstCardBackendUnavailable(const std::wstring& path, const std::wstring& chunk, const Parameters& parameters)
		: path(QString::fromStdWString(path)), chunk(chunk), parameters(parameters) {}
	QString libraryPath() const override { return path; }
	QString defaultPluginsDirectory() const override
	{
		return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/VSTPlugins");
	}
	bool loaded() const override { return false; }
	bool isVST3() const override { return false; }
	QString pluginName() const override { return {}; }
	bool panelsAvailable() const override { return false; }
	const std::wstring& chunkData() const override { return chunk; }
	const Parameters& paramMap() const override { return parameters; }
	Status status() const override { return {}; }
	bool embedded() const override { return false; }
	bool autoApplyDialog() const override { return autoApply; }
	void setAutoApplyDialog(bool value) override { autoApply = value; }
	void requestPlugin() override { emit statusChanged(); emit loadFinished(); }
	bool libraryDiffers(const QString& writtenPath) const override { return path != writtenPath; }
	void replaceLibrary(const QString& writtenPath) override
	{
		// No host can establish plug-in identity here. Keep the opaque state
		// intact while a user repairs the path; never discard it on load failure.
		path = writtenPath;
		emit statusChanged();
		emit loadFinished();
		emit stateChanged();
	}
	void setEmbedHost(QWidget*, std::function<void(bool)>) override {}
	void requestEmbed(bool) override { emit embedStateChanged(); }
	bool embedPending() const override { return false; }
	bool requestPanel(QWidget*) override { return false; }
	QString libraryPermissionWarning() const override { return {}; }
	QString chunkPermissionWarning() override { return {}; }
	void negotiate(VSTBusFacts&, const std::optional<VST3BusContract>&,
		const std::vector<std::wstring>&) override {}
private:
	QString path;
	std::wstring chunk;
	Parameters parameters;
	bool autoApply = true;
};
}

#ifndef EAPO_VST_ISOLATED
std::unique_ptr<VstCardBackend> makeVstCardBackend(VstCardBackend::Row,
	const std::wstring& path, const std::wstring& chunk, const VstCardBackend::Parameters& parameters)
{
#ifdef EAPO_HOST_PREVIEW
	// The phone gallery's loaded VST card (preview/PhoneShotsVst.h); nullptr
	// unless the gallery staged it.
	if (std::unique_ptr<VstCardBackend> preview = PhoneShotsVst::makeBackend(path, chunk, parameters))
		return preview;
#endif
	return std::make_unique<VstCardBackendUnavailable>(path, chunk, parameters);
}
#endif
