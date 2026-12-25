/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneShotsVst.h"

#include <cmath>
#include <functional>
#include <iterator>
#include <memory>

#include <QDir>
#include <QFileInfo>

#include "Editor/widgets/cards/VSTBusVerdict.h"
#include "Editor/widgets/cards/VstParameterPanel.h"
#include "Editor/widgets/cards/VstPluginLibrary.h"
#include "PreviewEditorSource.h"

namespace PhoneShotsVst
{
namespace
{
bool stagedOn = false;
QString stagedLibraryPath;
int parameterCount = 6;
Library libraryState = Library::Three;
VstPluginLibrary::Progress progressState;
WindowsPlugin windowsPlugin = WindowsPlugin::No;
// Moves on whenever what the staged plug-in lists changes (its count, the
// Windows state), so every source lists the new set.
int listGeneration = 0;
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

// The plug-in's own text for a value, one formula per kind of parameter: a
// level from -60 to 0 dB, a percentage, a decay from 0.1 to 10 s, a
// pre-delay up to 200 ms, a frequency from 20 Hz to 20 kHz on a log scale,
// a switch, and a choice of rooms.
QString levelText(double value)
{
	// Adding 0.0 turns a rounded -0.0 into 0.0, so the text never reads "-0.0".
	const double decibels = std::round((-60.0 + 60.0 * value) * 10.0) / 10.0 + 0.0;
	return QString::number(decibels, 'f', 1);
}

QString shareText(double value)
{
	return QString::number(qRound(value * 100.0));
}

QString secondsText(double value)
{
	return QString::number(0.1 + 9.9 * value, 'f', 2);
}

QString millisecondsText(double value)
{
	return QString::number(qRound(200.0 * value));
}

QString hertzText(double value)
{
	return QString::number(qRound(20.0 * std::pow(1000.0, value)));
}

QString switchText(double value)
{
	return value < 0.5 ? QStringLiteral("Off") : QStringLiteral("On");
}

QString roomText(double value)
{
	static const char* const rooms[] = { "Small studio booth", "Medium chamber",
		"Large concert hall with wooden balcony and stage", "Cathedral nave" };
	return QString::fromLatin1(rooms[qBound(0, int(value * 4.0), 3)]);
}

// A Windows reverb's parameters as the Windows engine host reports them:
// each value with the plug-in's text and unit, and one level the plug-in only
// reports (a meter). The room's text is long enough to need the value's cap.
struct WindowsParameter
{
	const char* name;
	const char* unit;
	bool writable;
	double value;
	QString (*text)(double);
};
const WindowsParameter windowsParameters[] = {
	{ "Dry level", "dB", true, 0.9, levelText },
	{ "Wet level", "dB", true, 47.5 / 60.0, levelText },
	{ "Output level", "dB", false, 45.8 / 60.0, levelText },
	{ "Early reflections", "", true, 0.6, roomText },
	{ "Size", "%", true, 0.38, shareText },
	{ "Decay", "s", true, 2.3 / 9.9, secondsText },
	{ "Pre-delay", "ms", true, 0.06, millisecondsText },
	{ "Low cut", "Hz", true, std::log(6.0) / std::log(1000.0), hertzText },
	{ "Freeze", "", true, 0.0, switchText },
};

QList<VstParameterSource::Parameter> windowsList()
{
	QList<VstParameterSource::Parameter> parameters;
	for (const WindowsParameter& row : windowsParameters)
	{
		VstParameterSource::Parameter parameter;
		parameter.id = quint32(parameters.size());
		parameter.name = QString::fromLatin1(row.name);
		parameter.value = row.value;
		parameter.writable = row.writable;
		parameter.display = row.text(row.value);
		parameter.unit = QString::fromLatin1(row.unit);
		parameters.append(parameter);
	}
	return parameters;
}

// What a source of the staged plug-in lists before anything is set.
QList<VstParameterSource::Parameter> listed()
{
	return windowsPlugin == WindowsPlugin::Editable ? windowsList() : previewParameters(parameterCount);
}

class PreviewParameterSource final : public VstParameterSource
{
public:
	using VstParameterSource::VstParameterSource;
	QString title() const override { return QStringLiteral("Room Reverb"); }
	QList<Parameter> parameters() const override
	{
		if (generation != listGeneration)
		{
			values = listed();
			generation = listGeneration;
		}
		return values;
	}
	void setParameter(quint32 id, double value) override
	{
		parameters();
		for (Parameter& parameter : values)
		{
			// The host refuses a parameter that is not writable; the
			// readback below shows it unchanged.
			if (parameter.id != id || !parameter.writable)
				continue;
			parameter.value = value;
			// The Windows host answers with the plug-in's text for the new
			// value.
			if (windowsPlugin == WindowsPlugin::Editable && id < std::size(windowsParameters))
				parameter.display = windowsParameters[id].text(value);
		}
		emit parametersChanged();
	}
	bool busy() const override { return false; }

private:
	mutable QList<Parameter> values;
	mutable int generation = -1;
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
	bool loaded() const override { return windowsPlugin != WindowsPlugin::Unavailable; }
	bool isVST3() const override { return true; }
	QString pluginName() const override { return QStringLiteral("Room Reverb"); }
	bool panelsAvailable() const override { return vstParameterPanelAvailable(); }
	const std::wstring& chunkData() const override { return chunk; }
	const Parameters& paramMap() const override { return parameters; }
	Status status() const override
	{
		// The sentence the phone's backend gives when the Windows engine host
		// cannot open an edit session, the host's own message after the
		// colon.
		if (windowsPlugin == WindowsPlugin::Unavailable)
			return { QStringLiteral("The parameters of this Windows plug-in could not be opened: %1")
						 .arg(QStringLiteral("The plug-in did not start.")),
				false, false, false };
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
	bool requestPanel(QWidget* parent) override
	{
		return windowsPlugin != WindowsPlugin::Unavailable && openVstParameterPanel(parent, &source);
	}
	bool editorAvailable() const override { return windowsPlugin == WindowsPlugin::Editable && vstEditorPanelAvailable(); }
	bool requestEditor(QWidget* parent) override
	{
		return editorAvailable() && openVstEditorPanel(parent, &editorSource, [this, parent]() { requestPanel(parent); });
	}
	PreviewEditorSource* editor() { return &editorSource; }
	QList<VstParameterSource::Parameter> listedParameters() const { return source.parameters(); }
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
	PreviewEditorSource editorSource;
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
	++listGeneration;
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

void setWindowsPlugin(WindowsPlugin state)
{
	windowsPlugin = state;
	++listGeneration;
	const QList<PreviewBackend*> backends = liveBackends;
	for (PreviewBackend* backend : backends)
		backend->kindChanged();
}

QList<VstParameterSource::Parameter> parameters()
{
	if (!liveBackends.isEmpty())
		return liveBackends.first()->listedParameters();
	return listed();
}

PreviewEditorSource* editor()
{
	return liveBackends.isEmpty() ? nullptr : liveBackends.first()->editor();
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
