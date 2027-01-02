/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Shared scaffolding of the skin gallery (Editor/SkinGallery.h) and the
	offscreen gates. The gallery's own renderers live beside this header in
	Editor/gallery/, one file per scene family.
*/

#pragma once

#include <functional>
#include <memory>
#include <string>

#include <QDir>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include "devices/AbstractAPOInfo.h"
#include "Editor/FilterTable.h"

class FilterCardRow;
class ISkin;
class QScrollArea;
class QToolBar;
class QWidget;

namespace SkinGalleryDetail
{
struct GalleryRow
{
	QString name;
	QString line;
};

// The representative rows every skin is judged on (see GallerySupport.cpp).
QList<GalleryRow> galleryRows();

// The built-in #246 profile as the codec writes it, which the Subwoofer
// Routing rows and their linked-profile fixture hold; empty on failure.
QByteArray subwooferRoutingPresetJson();

// Synthetic audio endpoints for the Device rows. Offscreen runners have no
// audio devices and the Device card only grows chips for enumerated
// endpoints, so without these the card renders as a lone master chip and the
// per-skin switch grammar is never judged. Three playback endpoints (one
// engaged, one idle, one without the APO - the blank hidden behind the
// reveal toggle) and one engaged capture endpoint cover the state family.
class GalleryAPOInfo : public AbstractAPOInfo
{
public:
	GalleryAPOInfo(const std::wstring& connection, const std::wstring& name, bool input, bool installed,
		unsigned channelCount = 2, unsigned long channelMask = 0x3, const std::wstring& guid = std::wstring(),
		bool receives = false)
		: connection(connection), name(name), input(input), installed(installed),
		channelCount(channelCount), channelMask(channelMask), guid(guid), receives(receives)
	{
	}

	Kind kind() const override {return Kind::Gallery;}

	std::wstring getConnectionName() const override
	{
		return connection;
	}

	std::wstring getDeviceName() const override
	{
		return name;
	}

	// The Send card lists its targets by GUID, so the playback endpoints
	// carry one; the Device rows match by getDeviceString() and ignore it.
	std::wstring getDeviceGuid() const override
	{
		return guid;
	}

	bool receivesFromEndpoints() const override
	{
		return receives;
	}

	// The card pre-selects a chip when the row's pattern matches this string
	// (DeviceCommand::matches) and serializes selections back as these exact
	// strings joined with "; " - keep them plain words so the gallery line
	// round-trips byte-identically.
	std::wstring getDeviceString() const override
	{
		return connection + L" " + name;
	}

	unsigned getChannelCount() const override
	{
		return channelCount;
	}

	unsigned getSampleRate() const override
	{
		return 48000;
	}

	unsigned long getChannelMask() const override
	{
		return channelMask;
	}

	bool isInput() const override
	{
		return input;
	}

	bool isInstalled() const override
	{
		return installed;
	}

	bool canBeUpgraded() const override
	{
		return false;
	}

	bool hasChanges() const override
	{
		return false;
	}

	bool isEnhancementsDisabled() const override
	{
		return false;
	}

	bool isDefaultDevice() const override
	{
		return false;
	}

	bool isDisabled() const override
	{
		return false;
	}

	bool isUnplugged() const override
	{
		return false;
	}

	void install() override
	{
	}

	void uninstall() override
	{
	}

	void reinstall() override
	{
	}

private:
	std::wstring connection;
	std::wstring name;
	bool input;
	bool installed;
	unsigned channelCount;
	unsigned long channelMask;
	std::wstring guid;
	bool receives;
};

void galleryDevices(QList<std::shared_ptr<AbstractAPOInfo>>& outputs, QList<std::shared_ptr<AbstractAPOInfo>>& inputs);
// Synthetic reference targets next to a synthetic config file; returns the
// config path, or an empty string on failure.
QString buildReferenceFiles(const QDir& outDir);
// A 16-bit PCM WAV of silence with the given shape, for a gate that needs a
// reference file buildReferenceFiles does not write.
bool writeWavFile(const QString& path, quint16 channels, quint32 sampleRate, quint32 frames);
// The fixed fixture folder under %TEMP%, independent of the output directory.
QDir galleryFixtureRoot();
QString buildFileDialogFixture(const QDir& fixtureRoot);
// Faithful chrome replica of MainWindow's toolbar.
QToolBar* buildToolbarReplica(QWidget* parent);
// A fresh FilterTable holding the given lines, hosted like MainWindow hosts
// it; returns the card rows in line order.
QList<FilterCardRow*> buildRows(QScrollArea& scrollArea, const QString& configPath, const QList<QString>& lines,
	std::shared_ptr<AbstractAPOInfo> device = nullptr, unsigned long channelMask = 0,
	FilterTable::RenderMode mode = FilterTable::ModernCards);
// Gates and whole-document probes opt in to --list-mode. Registered gallery
// scenes keep buildRows' cards default unless they explicitly choose rows.
FilterTable::RenderMode gateRenderMode();
QList<FilterCardRow*> buildGateRows(QScrollArea& scrollArea, const QString& configPath, const QList<QString>& lines,
	std::shared_ptr<AbstractAPOInfo> device = nullptr, unsigned long channelMask = 0);

// Installs the gallery's FileReferenceController::Policy: the reference cards
// skip the audio-service probe. For the rest of the process, as the
// environment variable it replaced was.
void installGalleryFileReferencePolicy();

// What every offscreen gate over gallery-built rows stands on: a scratch
// directory holding the synthetic reference targets (buildReferenceFiles) and
// the gallery's file-reference policy installed, so the reference cards
// resolve like the gallery's. The scratch directory lives as long as the
// fixture.
class GalleryFixture
{
public:
	// gate names the caller in the failure messages, e.g. "CardMoveTest".
	explicit GalleryFixture(const char* gate);
	GalleryFixture(const GalleryFixture&) = delete;
	GalleryFixture& operator=(const GalleryFixture&) = delete;

	// False when the scratch directory or a reference file could not be
	// written; the constructor has said which, and the gate counts it as a
	// failure of its GateVerdict (GateHarness.h).
	bool isValid() const;
	// The synthetic config file the rows resolve their references against.
	const QString& configPath() const;

private:
	QTemporaryDir scratch;
	QString config;
};

// Calls fn for every skin of the roster (Skins::all(), in SkinThemeData's
// order), dark first and then light: the walk the gates make.
void forEachSkinMode(const std::function<void(ISkin* skin, bool dark)>& fn);

// The rack engraved label's width contract: given the width its size hint
// asked for, an elidable label prints its whole text, and squeezed below it,
// it still elides. Returns the number of failing texts (GallerySelfTests.cpp).
int checkEngravedLabelFit();

// Every visible button of a captured scene that explains itself in a tooltip
// has a name in words for assistive technology (Editor/widgets/ButtonName.h):
// a button that shows an icon or a sign alone is otherwise announced as that
// sign, or with no name. Each kind of button is reported once per run.
// Returns the number of kinds newly found in this scene (GallerySelfTests.cpp).
int checkButtonNames(QWidget* scene, const QString& capture);

// In every listed skin and mode a tooltip is set in the skin's face, at the
// body text's size and weight. Returns the number of failures
// (GallerySelfTests.cpp).
int checkTooltipFaces(const QStringList& skinIds);
}
