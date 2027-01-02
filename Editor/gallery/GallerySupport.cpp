/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Shared scaffolding of the skin gallery and the offscreen gates: the
	synthetic audio endpoints, the fixture files, the toolbar replica, the FilterTable host, the gate fixture and the skin
	walk (GallerySupport.h).
*/

#include "Editor/gallery/GallerySupport.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include <QApplication>
#include <QDataStream>
#include <QFile>
#include <QFileInfo>
#include <QLayout>
#include <QScrollArea>
#include <QToolBar>
#include <QVector>

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "Editor/FilterTable.h"
#include "Editor/EditorGates.h"
#include "Editor/SkinManager.h"
#include "Editor/skins/Skins.h"
#include "Editor/widgets/FilterCardRow.h"
#include "Editor/widgets/MainToolbarKit.h"
#include "Editor/widgets/cards/FileReferenceController.h"
#include "dsp/IrRateConversion.h"
#include "Editor/widgets/cards/SpatialObjectsCardEditor.h"
#include "Editor/widgets/cards/VSTPluginSession.h"

namespace SkinGalleryDetail
{
QList<GalleryRow> galleryRows()
{
	// The gallery has no engine, so the Spatial objects rows get fixed
	// pictures (GalleryRows.cpp says which).
	SpatialObjectsCardEditor::useGalleryPictures();
	return listedGalleryRows();
}

void galleryDevices(QList<std::shared_ptr<AbstractAPOInfo>>& outputs, QList<std::shared_ptr<AbstractAPOInfo>>& inputs)
{
	// GUIDs for the Send card's target list: Headphones has the Device
	// Selector's Send option on, Digital Output does not.
	outputs.append(std::make_shared<GalleryAPOInfo>(L"Speakers", L"Example Audio", false, true, 2, 0x3,
		L"{0d6a0000-0000-4000-8000-000000000001}"));
	outputs.append(std::make_shared<GalleryAPOInfo>(L"Headphones", L"Example Audio", false, true, 2, 0x3,
		L"{0d6a0000-0000-4000-8000-000000000002}", true));
	outputs.append(std::make_shared<GalleryAPOInfo>(L"Digital Output", L"Example Audio", false, false, 2, 0x3,
		L"{0d6a0000-0000-4000-8000-000000000003}"));
	inputs.append(std::make_shared<GalleryAPOInfo>(L"Microphone", L"Example Audio", true, true));
}

// A canonical 16-bit PCM WAV of silence: enough for libsndfile to report the
// deterministic length / rate / channel readout the convolution cards print.
bool writeWavFile(const QString& path, quint16 channels, quint32 sampleRate, quint32 frames)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly))
		return false;
	QDataStream out(&file);
	out.setByteOrder(QDataStream::LittleEndian);
	const quint16 bitsPerSample = 16;
	const quint16 blockAlign = channels * bitsPerSample / 8;
	const quint32 dataSize = frames * blockAlign;
	out.writeRawData("RIFF", 4);
	out << quint32(36 + dataSize);
	out.writeRawData("WAVE", 4);
	out.writeRawData("fmt ", 4);
	out << quint32(16) << quint16(1) << channels << sampleRate
		<< quint32(sampleRate * blockAlign) << blockAlign << bitsPerSample;
	out.writeRawData("data", 4);
	out << dataSize;
	const QByteArray silence(dataSize, '\0');
	return out.writeRawData(silence.constData(), silence.size()) == silence.size();
}

namespace
{
// Interleaved 16-bit samples: lead frames of silence, then white noise under
// an exponential decay. The noise comes from a fixed linear congruential
// sequence, so the file has the same bytes on every run and every machine.
QVector<qint16> decayingNoiseBurst(quint16 channels, quint32 frames, quint32 lead, quint32 seed)
{
	QVector<qint16> samples(static_cast<qsizetype>(frames) * channels, 0);
	quint32 state = seed;
	for (quint32 i = lead; i < frames; ++i)
	{
		const double envelope = std::exp(-static_cast<double>(i - lead) / 400.0);
		for (quint16 c = 0; c < channels; ++c)
		{
			state = state * 1664525u + 1013904223u;
			const double noise = static_cast<double>(state >> 8) / 8388608.0 - 1.0;
			samples[static_cast<qsizetype>(i) * channels + c] = static_cast<qint16>(std::lround(noise * envelope * 16000.0));
		}
	}
	return samples;
}

// A canonical 16-bit PCM WAV holding samples (interleaved, channels wide).
bool writeWavSamples(const QString& path, quint16 channels, quint32 sampleRate, const QVector<qint16>& samples)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly))
		return false;
	QDataStream out(&file);
	out.setByteOrder(QDataStream::LittleEndian);
	const quint16 bitsPerSample = 16;
	const quint16 blockAlign = channels * bitsPerSample / 8;
	const quint32 dataSize = static_cast<quint32>(samples.size()) * (bitsPerSample / 8);
	out.writeRawData("RIFF", 4);
	out << quint32(36 + dataSize);
	out.writeRawData("WAVE", 4);
	out.writeRawData("fmt ", 4);
	out << quint32(16) << quint16(1) << channels << sampleRate
		<< quint32(sampleRate * blockAlign) << blockAlign << bitsPerSample;
	out.writeRawData("data", 4);
	out << dataSize;
	for (qint16 sample : samples)
		out << sample;
	return out.status() == QDataStream::Ok;
}

// The conversion the engine picks for samples played at deviceRate, from the
// same values libsndfile hands it (16-bit PCM divided by 32768).
IrConversionKind conversionKindAt(const QVector<qint16>& samples, quint16 channels, quint32 fileRate, quint32 deviceRate)
{
	const unsigned frames = static_cast<unsigned>(samples.size() / channels);
	std::vector<std::vector<double>> split(channels, std::vector<double>(frames));
	for (unsigned i = 0; i < frames; ++i)
		for (quint16 c = 0; c < channels; ++c)
			split[c][i] = samples[static_cast<qsizetype>(i) * channels + c] / 32768.0;
	return classifyIrRateConversion(split, frames, fileRate, deviceRate).kind;
}

bool writeConvolutionRateFixtures(const QDir& refsDir)
{
	// 100 ms at 44100 Hz, played on the gallery's 48000 Hz endpoint. The
	// first file starts after a quiet lead, so the engine converts it without
	// moving it (Centred); the second, stereo for the MultiConvolution
	// mapping, starts at frame 0 and is no minimum-phase response, so the
	// engine pads it (Padded). A fixture the engine would classify otherwise
	// fails the gallery instead of rendering a plausible wrong picture.
	const quint32 fileRate = 44100;
	const quint32 deviceRate = 48000;
	const QVector<qint16> late = decayingNoiseBurst(1, 4410, 1024, 0x2026u);
	const QVector<qint16> burst = decayingNoiseBurst(2, 4410, 0, 0x4410u);
	if (conversionKindAt(late, 1, fileRate, deviceRate) != IrConversionKind::Centred
		|| conversionKindAt(burst, 2, fileRate, deviceRate) != IrConversionKind::Padded)
		return false;
	return writeWavSamples(refsDir.filePath(QStringLiteral("rate44k_late.wav")), 1, fileRate, late)
		&& writeWavSamples(refsDir.filePath(QStringLiteral("rate44k_burst.wav")), 2, fileRate, burst);
}
}

// Synthetic reference targets for the gallery rows, next to a synthetic
// config file so relative references resolve: example.txt (Include),
// example.wav (Convolution, 100 ms mono) and brir.wav (MultiConvolution,
// 100 ms 4-channel - the "4 ch" readout and the L=0+1 R=2+3 routing view).
// missing.txt is deliberately absent. Returns the config path setLines gets,
// or an empty string on failure.
QString buildReferenceFiles(const QDir& outDir)
{
	QDir refsDir(outDir.filePath(QStringLiteral("refs")));
	if (!refsDir.mkpath(QStringLiteral(".")))
		return QString();

	QFile include(refsDir.filePath(QStringLiteral("example.txt")));
	if (!include.open(QIODevice::WriteOnly))
		return QString();
	include.write("# gallery include target\n");
	include.close();

	// A nested target so the location line (secondary metadata under the
	// name) and its per-skin treatment appear in the judged set.
	if (!refsDir.mkpath(QStringLiteral("Surround")))
		return QString();
	QFile nested(refsDir.filePath(QStringLiteral("Surround/example.txt")));
	if (!nested.open(QIODevice::WriteOnly))
		return QString();
	nested.write("# gallery nested include target\n");
	nested.close();

	// A linked Subwoofer Routing profile in the nested folder, so that card
	// shows its folder button and location line (subwooferrouting_linked).
	const QByteArray profileJson = subwooferRoutingPresetJson();
	QFile profile(refsDir.filePath(QStringLiteral("Surround/front-rear-41.swxt.json")));
	if (profileJson.isEmpty() || !profile.open(QIODevice::WriteOnly))
		return QString();
	profile.write(profileJson);
	profile.close();

	if (!writeWavFile(refsDir.filePath(QStringLiteral("example.wav")), 1, 48000, 4800))
		return QString();
	if (!writeWavFile(refsDir.filePath(QStringLiteral("brir.wav")), 4, 48000, 4800))
		return QString();
	if (!writeConvolutionRateFixtures(refsDir))
		return QString();

	QFile config(refsDir.filePath(QStringLiteral("gallery.txt")));
	if (!config.open(QIODevice::WriteOnly))
		return QString();
	config.write("# gallery config anchor - references resolve relative to this file\n");
	config.close();
	return refsDir.filePath(QStringLiteral("gallery.txt"));
}

// Pin a file or directory's timestamps to a fixed instant so the file
// dialog's Detail date column is identical between runs on the same machine.
// Directories need the Win32 path: QFile::setFileTime only opens files.
bool pinFileTime(const QString& path)
{
	HANDLE handle = CreateFileW(reinterpret_cast<const wchar_t*>(path.utf16()), FILE_WRITE_ATTRIBUTES,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
		FILE_FLAG_BACKUP_SEMANTICS, nullptr);
	if (handle == INVALID_HANDLE_VALUE)
		return false;
	SYSTEMTIME systemTime = {};
	systemTime.wYear = 2026;
	systemTime.wMonth = 1;
	systemTime.wDay = 1;
	systemTime.wHour = 12;
	FILETIME fileTime;
	SystemTimeToFileTime(&systemTime, &fileTime);
	const bool ok = SetFileTime(handle, &fileTime, &fileTime, &fileTime) != 0;
	CloseHandle(handle);
	return ok;
}

// The gallery's fixture root: a fixed folder under %TEMP% with a constant
// name, independent of the output directory. The file dialog's "Look in" text
// and the reference cards' location lines print fixture paths, so fixtures
// under the output directory made those scenes differ whenever the gallery
// wrote somewhere else. run() recreates the folder on every run.
QDir galleryFixtureRoot()
{
	return QDir(QDir::temp().filePath(QStringLiteral("EAPO-SkinGallery-Fixtures")));
}

// Fixture tree for the file-dialog chrome shot: two folders and two matching
// configurations, every entry's timestamps pinned so the Detail view's
// name/size/date cells do not depend on when the gallery ran.
// Returns the directory the dialog opens on, or an empty string on failure.
QString buildFileDialogFixture(const QDir& fixtureRoot)
{
	QDir fixtureDir(fixtureRoot.filePath(QStringLiteral("filedialog")));
	if (!fixtureDir.mkpath(QStringLiteral("config")) || !fixtureDir.mkpath(QStringLiteral("IRs")))
		return QString();

	const auto writeText = [&fixtureDir](const QString& name, const QByteArray& content)
	{
		QFile file(fixtureDir.filePath(name));
		if (!file.open(QIODevice::WriteOnly))
			return false;
		file.write(content);
		file.close();
		return pinFileTime(fixtureDir.filePath(name));
	};
	if (!writeText(QStringLiteral("demo.txt"), QByteArrayLiteral("# gallery demo config\nPreamp: -6 dB\n")))
		return QString();
	if (!writeText(QStringLiteral("voice - bass boost.txt"), QByteArrayLiteral("# gallery demo config\nPreamp: -3 dB\n")))
		return QString();
	if (!writeWavFile(fixtureDir.filePath(QStringLiteral("IRs/room.wav")), 2, 48000, 4800))
		return QString();
	if (!pinFileTime(fixtureDir.filePath(QStringLiteral("IRs/room.wav"))))
		return QString();
	for (const QString& dir : { QStringLiteral("config"), QStringLiteral("IRs") })
		if (!pinFileTime(fixtureDir.filePath(dir)))
			return QString();
	if (!pinFileTime(fixtureDir.absolutePath()))
		return QString();
	return fixtureDir.absolutePath();
}

// Faithful chrome replica of MainWindow's toolbar: same object names, same
// widget train, dummy data where the real one reads devices. The gallery
// judges chrome, not data, and constructing the real toolbar would drag in
// device enumeration (flaky on machines without audio endpoints).
QToolBar* buildToolbarReplica(QWidget* parent)
{
	QToolBar* toolBar = new QToolBar(parent);
	MainToolbarKit::Content content;
	content.instantMode = QStringLiteral("Instant mode");
	content.saved = QStringLiteral("Saved");
	content.device = QStringLiteral("Device");
	content.channels = QStringLiteral("Channels");
	content.deviceValue = QStringLiteral("Default (Speakers - Example Audio)");
	content.channelValue = QStringLiteral("7.1 surround");
	content.formatText = QStringLiteral("Passthrough");
	content.formatSeverity = QStringLiteral("warning");
	content.formatVisible = true;
	MainToolbarKit::populate(toolBar, content, true);
	SkinManager::instance()->styleMainToolbar(toolBar);
	return toolBar;
}

FilterTable::RenderMode gateRenderMode()
{
	EditorGates::noteListModeSkin(SkinManager::instance()->currentSkinId());
	return EditorGates::headlessListMode() == EditorSettings::ListMode::Rows
		? FilterTable::ModernRows : FilterTable::ModernCards;
}

QList<FilterCardRow*> buildGateRows(QScrollArea& scrollArea, const QString& configPath, const QList<QString>& lines,
	std::shared_ptr<AbstractAPOInfo> device, unsigned long channelMask)
{
	return buildRows(scrollArea, configPath, lines, device, channelMask, gateRenderMode());
}

// Build a fresh FilterTable holding the given lines and return the card row
// widgets in line order. The table must be built after applySkin so every row
// is polished once against the active stylesheet, mirroring the real skin
// switch flow (clearRows + updateGuis).
QList<FilterCardRow*> buildRows(QScrollArea& scrollArea, const QString& configPath, const QList<QString>& lines,
	std::shared_ptr<AbstractAPOInfo> device, unsigned long channelMask, FilterTable::RenderMode mode)
{
	// Mirror MainWindow's hosting: widgetResizable makes the scroll area drive
	// the table's width, which FilterCardRow::sizeHint reads back through
	// getPreferredWidth(). Without it the table never gets a real size and
	// every row collapses to a few pixels.
	scrollArea.setWidgetResizable(true);
	FilterTable* table = new FilterTable();
	table->setRenderMode(qEnvironmentVariableIsSet("EAPO_GALLERY_LEGACY") ? FilterTable::LegacyEditor : mode);
	scrollArea.setWidget(table);
	QList<std::shared_ptr<AbstractAPOInfo>> outputDevices, inputDevices;
	galleryDevices(outputDevices, inputDevices);
	// The card path renders deviceless by default (its editors derive their
	// ports from the command text); a caller that judges device-channel
	// seeding (the Copy fold scenes) passes its own synthetic endpoint. The
	// heritage dump selects a synthetic device likewise: the legacy
	// CopyFilterGUI scene only populates through setChannelFlow(), which
	// is empty without one.
	if (device != nullptr)
		table->updateDeviceAndChannelMask(device, channelMask);
	else if (qEnvironmentVariableIsSet("EAPO_GALLERY_LEGACY") && !outputDevices.isEmpty())
		table->updateDeviceAndChannelMask(outputDevices.first(), 0);
	else
		table->updateDeviceAndChannelMask(nullptr, 0);
	table->initialize(&scrollArea, outputDevices, inputDevices);
	// The config path anchors relative reference resolution to the synthetic
	// target files (buildReferenceFiles) and namespaces per-file row prefs in
	// the registry; the gallery only reads prefs, never saves them.
	table->setLines(configPath, lines);
	table->updateGuis();
	VSTPluginSession::waitForPendingLoads(30000);
	scrollArea.show();
	// Flush the posted polish/layout events, then force the grid to assign row
	// geometry before grabbing.
	QApplication::processEvents();
	if (table->layout() != nullptr)
		table->layout()->activate();
	QApplication::processEvents();
	return table->findChildren<FilterCardRow*>(QString(), Qt::FindDirectChildrenOnly);
}

void installGalleryFileReferencePolicy()
{
	// The reference cards skip the audio-service ACL probe, which has no
	// meaningful answer for freshly written scratch files (audit #467 TD-75:
	// this used to be the EAPO_SKIN_GALLERY environment variable).
	FileReferenceController::Policy policy;
	policy.checkAudioService = false;
	// Every scene must render the same each time: the cards ask whether
	// their file exists synchronously here instead of showing "checking"
	// until a background answer lands (audit #467 TD-59).
	policy.probePresenceInBackground = false;
	FileReferenceController::installPolicy(policy);
}

GalleryFixture::GalleryFixture(const char* gate)
{
	if (!scratch.isValid())
	{
		qWarning("%s: cannot create a scratch directory", gate);
		return;
	}
	installGalleryFileReferencePolicy();
	config = buildReferenceFiles(QDir(scratch.path()));
	if (config.isEmpty())
		qWarning("%s: cannot write reference target files", gate);
}

bool GalleryFixture::isValid() const
{
	return !config.isEmpty();
}

const QString& GalleryFixture::configPath() const
{
	return config;
}

void forEachSkinMode(const std::function<void(ISkin* skin, bool dark)>& fn)
{
	for (ISkin* skin : Skins::all())
	{
		for (const bool dark : { true, false })
			fn(skin, dark);
	}
}
}
