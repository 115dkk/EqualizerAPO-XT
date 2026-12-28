/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Modern card body for VSTPlugin rows. The plugin lifecycle (initialise,
	open panel, embed, state read-back) is VSTPluginSession's and the row's
	document state (bus contract, channel fill) is VSTRowDocument's; both are
	shared with the legacy VSTPluginFilterGUI. This card builds its
	card-native controls around them and reproduces the line on store(). The
	--selftest-vst round-trip test pins that the state survives
	parse -> store -> parse without loss.

	The plugin is presented as a named device, not a file with a path. The
	card renders through the active skin's
	ReferenceCardView - plugin display name first (effGetEffectName), the DLL
	location as secondary metadata, a VST2/VST3 format badge, the broken
	library as a missing-state transition with a Locate recovery entry, and
	the name itself as the open-panel affordance (DAW slot grammar).
*/

#pragma once

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include "Editor/IFilterGUI.h"
#include "Editor/widgets/cards/ReferenceCardView.h"
#include "Editor/widgets/cards/VSTBusVerdict.h"
#include "Editor/widgets/cards/VstCardBackend.h"
#include "Editor/widgets/cards/VSTRowDocument.h"
#ifdef _WIN32
// Windows sources still expect the session and the plug-in library to
// arrive with this header, as they did before it became portable.
#include "Editor/widgets/cards/VSTPluginSession.h"
#include "vst/VSTPluginLibrary.h"
#endif


class QToolButton;
class QPushButton;
class QFrame;
class QPlainTextEdit;
class QAction;
class FileReferenceController;
class FilterTable;
class VSTBusStrip;
class VSTSlotFillBlock;
class VSTSlotFillRail;

class VSTCardEditor : public IFilterGUI
{
	Q_OBJECT

public:
#ifdef Q_OS_WIN
	VSTCardEditor(std::shared_ptr<VSTPluginLibrary> library, const std::wstring& chunkData,
		const std::unordered_map<std::wstring, float>& paramMap, bool stereoInput = false,
		const std::optional<VST3BusContract>& busContract = std::nullopt,
		std::vector<std::wstring> deviceChannelNames = std::vector<std::wstring>(),
		FilterTable* filterTable = nullptr,
		QWidget* parent = nullptr,
		std::vector<std::wstring> inputChannels = {},
		std::vector<std::wstring> outputChannels = {});
#endif
	VSTCardEditor(std::unique_ptr<VstCardBackend> backend, bool stereoInput = false,
		const std::optional<VST3BusContract>& busContract = std::nullopt,
		std::vector<std::wstring> deviceChannelNames = std::vector<std::wstring>(),
		FilterTable* filterTable = nullptr,
		QWidget* parent = nullptr,
		std::vector<std::wstring> inputChannels = {},
		std::vector<std::wstring> outputChannels = {});
	~VSTCardEditor() override;

	void store(QString& command, QString& parameters) override;
	void setChannelFlow(const ChannelFlowAtLine& flow) override;
	void loadPreferences(const QVariantMap& prefs) override;
	void storePreferences(QVariantMap& prefs) override;
#ifdef Q_OS_WIN
	const VSTPluginSession* pluginSession() const;
#endif

private slots:
	void openPanel();
	void openParameters();
	void panelButtonClicked();
	void pluginStateChanged();
	void pluginLoadFinished();
	void newPluginLoaded(VST3BusWidths defaults);
	void pathCommitted(const QString& text);
	void selectFile();
	void importToConfig();
	void embedToggled(bool checked);
	void embedStateChanged();
	void busLayoutsPicked(VST3BusLayout input, VST3BusLayout output);
	void removeBusLayouts();
	void fillSlotPicked(int slot, const QString& value, bool output);
	void fillLatchToggled();
	void removeChannelFill();

private:
	void updateReferenceState();
	void updateBusControls();
	void updateFillRails();
	void updatePermissionWarning();

	// The bus contract and the per-slot channel fill, edited through the
	// bus strip and the two fill rails, against the selection
	// setChannelFlow delivers.
	VSTRowDocument document;
	std::unique_ptr<VstCardBackend> session;
	// The fold state of the two rails (only meaningful while both exist).
	// Persisted per row; defaults to collapsed while both sides are still
	// implicit so untouched contract cards keep their height.
	bool fillCollapsed = false;
	bool fillCollapsedFromPrefs = false;
	// The active device's channel names, for Auto-direction negotiation
	// hints; empty in contexts without a filter table (tests, previews).
	std::vector<std::wstring> deviceChannelNames;
	// The bus verdict updateBusControls last drew; its long-form message
	// rides the reference card's status line (the strip itself only carries
	// the compact verdict), consumed by updateReferenceState.
	VSTBusVerdict busVerdict;

	FileReferenceController* reference = nullptr;
	// The audio-service answer for the library, and the library and
	// configuration it was asked about ("<library>\n<config>"); asked off the
	// UI thread (audit #467 TD-59), read by updateReferenceState.
	QString audioServiceQuestion;
	QString audioServiceAnswer;
	// updateReferenceState is running: an answer that comes at once is read
	// by that pass instead of starting another.
	bool updatingReferenceState = false;
	// The filter table owning this row; nullptr in contexts without one
	// (tests, previews), which merely hides the import affordance.
	FilterTable* filterTable = nullptr;

	ReferenceCardView* view = nullptr;
	QToolButton* selectButton = nullptr;
	QToolButton* importButton = nullptr;
	QPushButton* openPanelButton = nullptr;
	// The phone's parameter sheet action; nullptr on the desktop.
	QPushButton* parametersButton = nullptr;
	QToolButton* optionsButton = nullptr;
	QAction* embedAction = nullptr;
	QAction* removeBusAction = nullptr;
	QAction* removeFillAction = nullptr;
	VSTBusStrip* busStrip = nullptr;
	// The channel fill: the two split rails, or the joined block, whichever
	// the skin's vstSlotFillArrangement chose when the card was built (the
	// other pointers stay null).
	VSTSlotFillRail* inputRail = nullptr;
	VSTSlotFillRail* outputRail = nullptr;
	VSTSlotFillBlock* fillBlock = nullptr;
	QFrame* frame = nullptr;
	QPlainTextEdit* warningTextEdit = nullptr;
};
