/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once
#include <QObject>
#include <QString>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include "vst/VST3BusLayout.h"

class QWidget;
struct VSTBusFacts;
#ifdef Q_OS_WIN
class VSTPluginLibrary;
class VSTPluginSession;
#endif

// Config editing does not require a running host. The Windows adapter owns the
// in-process session; the future out-of-process host implements this same port.
class VstCardBackend : public QObject
{
	Q_OBJECT
public:
	enum class Row { Card, Legacy };
	struct Status
	{
		QString text;
		bool critical = false;
		bool libraryMissing = false;
		bool loading = false;
	};
	using Parameters = std::unordered_map<std::wstring, float>;
	using QObject::QObject;
	~VstCardBackend() override = default;
	virtual QString libraryPath() const = 0;
	virtual QString defaultPluginsDirectory() const = 0;
	virtual bool loaded() const = 0;
	virtual bool isVST3() const = 0;
	virtual QString pluginName() const = 0;
	virtual bool panelsAvailable() const = 0;
	virtual const std::wstring& chunkData() const = 0;
	virtual const Parameters& paramMap() const = 0;
	virtual Status status() const = 0;
	virtual bool embedded() const = 0;
	virtual bool autoApplyDialog() const = 0;
	virtual void setAutoApplyDialog(bool value) = 0;
	bool loading() const { return status().loading; }
	virtual void requestPlugin() = 0;
	virtual bool libraryDiffers(const QString& writtenPath) const = 0;
	virtual void replaceLibrary(const QString& writtenPath) = 0;
	virtual void setEmbedHost(QWidget* host, std::function<void(bool)> showHost) = 0;
	virtual void requestEmbed(bool enable) = 0;
	virtual bool embedPending() const = 0;
	virtual bool requestPanel(QWidget* parent) = 0;
	// The plug-in's own editor shown from another process (VstEditorPanel.h).
	// Where it exists, requestPanel keeps opening the parameter list and the
	// card offers both; requestEditor returns false when no view opened.
	virtual bool editorAvailable() const { return false; }
	virtual bool requestEditor(QWidget*) { return false; }
	virtual QString libraryPermissionWarning() const = 0;
	virtual QString chunkPermissionWarning() = 0;
	virtual void negotiate(VSTBusFacts& facts, const std::optional<VST3BusContract>& contract,
		const std::vector<std::wstring>& channelNames) = 0;
#ifdef Q_OS_WIN
	virtual const VSTPluginSession* windowsSession() const = 0;
#endif
signals:
	void statusChanged();
	void loadFinished();
	// replaceLibrary put a plug-in into the row that the row did not hold
	// before. It comes ahead of the stateChanged that stores the line, so a
	// default the row picks for the new plug-in is stored with it. defaults
	// is VSTPluginInstance::defaultBusWidths. Only a backend that can
	// negotiate a bus layout sends it.
	void newPluginLoaded(VST3BusWidths defaults);
	void stateChanged();
	void embedStateChanged();
	void automated();
	void sizeRequested(int width, int height);
	void chunkPermissionWarningChanged();
	void libraryPermissionWarningChanged();
};

std::unique_ptr<VstCardBackend> makeVstCardBackend(VstCardBackend::Row row,
	const std::wstring& path, const std::wstring& chunk, const VstCardBackend::Parameters& parameters);
#ifdef Q_OS_WIN
std::unique_ptr<VstCardBackend> makeVstCardBackend(VstCardBackend::Row row,
	std::shared_ptr<VSTPluginLibrary> library, const std::wstring& chunk, const VstCardBackend::Parameters& parameters);
#endif
