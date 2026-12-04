/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneShotsVst.h"

#include <functional>
#include <memory>

#include <QDir>
#include <QFileInfo>

#include "Editor/widgets/cards/VSTBusVerdict.h"
#include "Editor/widgets/cards/VstParameterPanel.h"
#include "Editor/widgets/cards/VstPluginLibrary.h"

namespace PhoneShotsVst
{
namespace
{
bool stagedOn = false;
QString stagedLibraryPath;
int parameterCount = 6;
Library libraryState = Library::Three;
VstPluginLibrary::Progress progressState;
bool windowsPlugin = false;
class PreviewBackend;
QList<PreviewBackend*> liveBackends;

// A reverb's parameters, in the order a real one lists them.
QList<VstParameterSource::Parameter> previewParameters(int count)
{
	static const char* const names[] = { "Dry level", "Early level", "Late level", "Size", "Width",
		"Decay", "Pre-delay", "Diffuse", "Low cut", "High cut", "Low crossover", "High crossover",
		"Low multiplier", "High multiplier", "Spin", "Wander", "Modulation", "Early send" };
	const int named = int(sizeof(names) / sizeof(names[0]));
	QList<VstParameterSource::Parameter> parameters;
	for (int index = 0; index < count; ++index)
	{
		VstParameterSource::Parameter parameter;
		parameter.id = quint32(index);
		parameter.name = index < named ? QString::fromLatin1(names[index])
			: QStringLiteral("Band %1 gain").arg(index - named + 1);
		// Values that look set by hand, not a ramp.
		parameter.value = double((index * 37 + 23) % 100) / 100.0;
		parameters.append(parameter);
	}
	return parameters;
}

class PreviewParameterSource final : public VstParameterSource
{
public:
	using VstParameterSource::VstParameterSource;
	QString title() const override { return QStringLiteral("Room Reverb"); }
	QList<Parameter> parameters() const override
	{
		if (values.size() != parameterCount)
			values = previewParameters(parameterCount);
		return values;
	}
	void setParameter(quint32 id, double value) override
	{
		for (Parameter& parameter : values)
		{
			if (parameter.id == id)
				parameter.value = value;
		}
		emit parametersChanged();
	}
	bool busy() const override { return false; }

private:
	mutable QList<Parameter> values;
};

class PreviewBackend final : public VstCardBackend
{
public:
	PreviewBackend(const std::wstring& path, const std::wstring& chunk, const Parameters& parameters)
		: path(QString::fromStdWString(path)), chunk(chunk), parameters(parameters)
	{
		liveBackends.append(this);
	}
	~PreviewBackend() override { liveBackends.removeAll(this); }
	// The Windows answer draws the card again, as a finished load would.
	void kindChanged()
	{
		emit statusChanged();
		emit loadFinished();
	}
	QString libraryPath() const override { return path; }
	QString defaultPluginsDirectory() const override { return QFileInfo(stagedLibraryPath).absolutePath(); }
	bool loaded() const override { return !windowsPlugin; }
	bool isVST3() const override { return true; }
	QString pluginName() const override { return QStringLiteral("Room Reverb"); }
	bool panelsAvailable() const override { return vstParameterPanelAvailable(); }
	const std::wstring& chunkData() const override { return chunk; }
	const Parameters& paramMap() const override { return parameters; }
	Status status() const override
	{
		// The sentence the Android backend gives (VstCardBackendIsolated.cpp).
		if (windowsPlugin)
			return { QStringLiteral("Parameters of Windows plug-ins cannot be shown on this phone yet."), false, false,
				false };
		return {};
	}
	bool embedded() const override { return false; }
	bool autoApplyDialog() const override { return true; }
	void setAutoApplyDialog(bool) override {}
	void requestPlugin() override { emit statusChanged(); emit loadFinished(); }
	bool libraryDiffers(const QString& writtenPath) const override { return path != writtenPath; }
	void replaceLibrary(const QString& writtenPath) override
	{
		path = writtenPath;
		emit statusChanged();
		emit loadFinished();
		emit stateChanged();
	}
	void setEmbedHost(QWidget*, std::function<void(bool)>) override {}
	void requestEmbed(bool) override { emit embedStateChanged(); }
	bool embedPending() const override { return false; }
	bool requestPanel(QWidget* parent) override { return !windowsPlugin && openVstParameterPanel(parent, &source); }
	QString libraryPermissionWarning() const override { return {}; }
	QString chunkPermissionWarning() override { return {}; }
	void negotiate(VSTBusFacts& facts, const std::optional<VST3BusContract>&, const std::vector<std::wstring>&) override
	{
		// The staged plug-in takes whatever the line asks for, stereo.
		facts.accepted = true;
		facts.negotiatedInput = VST3BusLayout::Stereo;
		facts.negotiatedOutput = VST3BusLayout::Stereo;
		facts.negotiatedInputChannels = 2;
		facts.negotiatedOutputChannels = 2;
	}

private:
	QString path;
	std::wstring chunk;
	Parameters parameters;
	PreviewParameterSource source;
};

class PreviewLibrary final : public VstPluginLibrary
{
public:
	using VstPluginLibrary::VstPluginLibrary;
	QList<Entry> entries() const override
	{
		if (libraryState == Library::Empty)
			return {};
		const QString folder = QFileInfo(stagedLibraryPath).absolutePath();
		if (libraryState == Library::Kinds)
			return { { QStringLiteral("Graphic Equalizer"), QDir(folder).filePath(QStringLiteral("GraphicEqualizer.so")), false,
						 Kind::Android },
				{ QStringLiteral("Room Reverb"), stagedLibraryPath, true, Kind::Windows },
				{ QStringLiteral("Tape Saturator"), QDir(folder).filePath(QStringLiteral("TapeSaturator.so")), false,
					Kind::Linux } };
		return { { QStringLiteral("Graphic Equalizer"), QDir(folder).filePath(QStringLiteral("GraphicEqualizer.so")), false },
			{ QStringLiteral("Room Reverb"), stagedLibraryPath, true },
			{ QStringLiteral("Tube Compressor"), QDir(folder).filePath(QStringLiteral("TubeCompressor.vst3")), true } };
	}
	void importFrom(const QUrl&) override
	{
		if (libraryState == Library::FailingImport)
			emit failed(QStringLiteral("That file is not a VST plug-in built for this phone."));
	}
	Progress progress() const override { return progressState; }
	void unpackRuntime() override { setProgress(Activity::Idle); }
	void cancelImport() override { setProgress(Activity::Idle); }
	void remove(const QString&) override {}
};
}

void setStaged(bool staged, const QString& path)
{
	stagedOn = staged;
	stagedLibraryPath = path;
}

bool staged()
{
	return stagedOn;
}

QString stagedPath()
{
	return stagedLibraryPath;
}

void setParameterCount(int count)
{
	parameterCount = qMax(0, count);
}

void setLibrary(Library state)
{
	libraryState = state;
	if (stagedOn)
		emit library()->changed();
}

void setProgress(VstPluginLibrary::Activity activity, qint64 done, qint64 total)
{
	progressState = { activity, done, total };
	if (stagedOn)
		emit library()->progressChanged();
}

void failImport(const QString& message)
{
	setProgress(VstPluginLibrary::Activity::Idle);
	if (stagedOn)
		emit library()->failed(message);
}

void setWindowsPlugin(bool windows)
{
	windowsPlugin = windows;
	const QList<PreviewBackend*> backends = liveBackends;
	for (PreviewBackend* backend : backends)
		backend->kindChanged();
}

VstPluginLibrary* library()
{
	if (!stagedOn)
		return nullptr;
	static PreviewLibrary* instance = new PreviewLibrary();
	return instance;
}

std::unique_ptr<VstCardBackend> makeBackend(const std::wstring& path, const std::wstring& chunk,
	const VstCardBackend::Parameters& parameters)
{
	if (!stagedOn || QDir::cleanPath(QString::fromStdWString(path)) != QDir::cleanPath(stagedLibraryPath))
		return nullptr;
	return std::make_unique<PreviewBackend>(path, chunk, parameters);
}
}
