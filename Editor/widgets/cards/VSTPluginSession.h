/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The Editor's session with one VST plug-in, shared by the modern card
	(VSTCardEditor) and the legacy row (VSTPluginFilterGUI): loading the
	library and reporting why it failed, the preview instance and its
	automation callback, the panel (the plug-in's dialog, or embedded into a
	host widget the row hands over), what the user asked of the panel while
	the library was still loading (VSTPanelIntent), the idle poll that reads
	the plug-in's state back (sooner when the plug-in called automate,
	VSTAutomatedRead), and the permission warnings. Both widgets used
	to carry a copy of all of this (audit #348 B1, audit #422 D3); they now
	only build their controls, forward user actions here and draw what this
	reports.

	It owns no display widgets. The load and panel messages both rows show
	use the legacy row's translation context, where they come from (audit
	#422 TD-57); the card's own texts stay with the card.
*/

#pragma once

#include "ReferenceProbeRequests.h"
#include "VSTBusVerdict.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QString>

#include "Editor/helpers/PanelPreviewFeeder.h"
#include "Editor/helpers/PluginLoadQueue.h"
#include "Editor/helpers/VstPanelCall.h"
#include "Editor/widgets/cards/VSTAutomatedRead.h"
#include "Editor/widgets/cards/VSTPanelIntent.h"
#include "vst/PanelOpening.h"
#include "vst/VSTPluginInstance.h"
#include "vst/VSTPluginLibrary.h"

class QEvent;
class QWidget;
class VSTPluginFilterGUIDialog;

class VSTPluginSession : public QObject
{
	Q_OBJECT

public:
	// The row this session serves. The legacy row names a missing library
	// in its status text; the card shows it as a state instead.
	enum class Row
	{
		Card,
		Legacy
	};

	// The outcome of the last load attempt or panel opening.
	struct Status
	{
		// The loaded plug-in's name, or why loading or opening failed.
		QString text;
		bool critical = false;
		// No library selected, or the file is not there.
		bool libraryMissing = false;
		// The library is being loaded on the loader thread. The text stays empty;
		// the row decides how to present the transient state.
		bool loading = false;
	};

	VSTPluginSession(Row row, std::shared_ptr<VSTPluginLibrary> library, std::wstring chunkData,
		std::unordered_map<std::wstring, float> paramMap);
	~VSTPluginSession() override;

	const std::shared_ptr<VSTPluginLibrary>& library() const;
	// The Editor's own plug-in instance; nullptr until a load succeeds.
	VSTPluginInstance* instance() const;
	// After a call through instance(), discard a detached wrapper and report
	// the load failure before the row examines the result.
	bool endIfDetached();
	const std::wstring& chunkData() const;
	const std::unordered_map<std::wstring, float>& paramMap() const;
	const Status& status() const;
	bool embedded() const;
	bool autoApplyDialog() const;
	void setAutoApplyDialog(bool autoApply);
	bool loading() const;

	// Requests the library load without blocking the UI thread, then creates the
	// instance on the UI thread. loadFinished is emitted for synchronous and
	// asynchronous completion alike.
	void requestPlugin();
	// Reads every embedded panel's plug-in state now and emits stateChanged
	// where it moved, instead of waiting for the idle read-back (at most once
	// a second). A save runs this first so the file holds what the panels
	// show.
	static void readBackEmbeddedPanels();
	// Requests whose completion callbacks have not yet run on the UI thread.
	static int pendingLoads();
	// Waits for them, handling events meanwhile; false after timeoutMs.
	static bool waitForPendingLoads(int timeoutMs);
	// True when writtenPath (the path as the row shows it) differs from the
	// loaded library's path.
	bool libraryDiffers(const QString& writtenPath) const;
	// Switches to the library writtenPath names, resolved against the
	// default VSTPlugins directory, and loads it. The plug-in state starts
	// over unless the new plug-in has the old one's unique ID; stateChanged
	// follows once the new library's load finished. An embedded panel (or
	// one waiting for its load) closes before the old instance goes and the
	// new plug-in embeds into the same host again.
	void replaceLibrary(const QString& writtenPath);

	// Where the row embeds the panel: host is the widget the panel goes into,
	// showHost shows or hides it together with whatever the row swaps it
	// with. The row calls this once, before its first requestEmbed.
	void setEmbedHost(QWidget* host, std::function<void(bool shown)> showHost);
	// The embed option. On: embeds the panel into the host now, or, with no
	// instance yet, requests the load and embeds once it lands (a failed load
	// drops the option). Off: takes the panel out and drops a waiting embed.
	// embedStateChanged follows. A panel that could not open is reported
	// through the status.
	void requestEmbed(bool enable);
	// An embed waits for the library's load.
	bool embedPending() const;
	// Opens the plug-in's own dialog, modal, over dialogParent, now or once a
	// requested load lands; nothing while the panel is embedded. Returns true
	// when it requested that load (the row then shows its loading state).
	// Emits stateChanged when the dialog is applied or accepted with the state
	// moved; reports a panel that could not open through the status.
	bool requestPanel(QWidget* dialogParent);

	// The library-readability warning the legacy row shows (the card carries
	// the same verdict on its status line); empty when the audio service can
	// read the library.
	QString libraryPermissionWarning() const;
	// The files the saved plug-in state points to that the audio service
	// cannot read, as warning text; empty when there are none. The scan asks
	// the file system about every path in the chunk, which blocks on a
	// disconnected network drive, so it runs on the background probe thread
	// (audit #467 TD-59): this returns the last answer and, when the chunk
	// changed since, asks again; chunkPermissionWarningChanged follows the
	// answer. An answer for a chunk replaced meanwhile is dropped.
	QString chunkPermissionWarning();

protected:
	// Follows the embedded panel's window to a display with another scale.
	bool eventFilter(QObject* watched, QEvent* event) override;

signals:
	// status() changed.
	void statusChanged();
	// A requested load finished, including a synchronous fast path.
	void loadFinished();
	// replaceLibrary landed with a plug-in the row did not hold before. Not for
	// the same plug-in loaded from another place, and not for a missing file
	// found again under its own name: those rows keep what they had. Comes
	// before the stateChanged that stores the replaced library's line. defaults
	// is the instance's defaultBusWidths.
	void newPluginLoaded(VST3BusWidths defaults);
	// The plug-in state changed (dialog applied or accepted, the idle
	// read-back found a change, a replaced library finished loading); the row
	// must store its line again.
	void stateChanged();
	// embedded() or embedPending() changed, or an embed the row asked for
	// cannot happen: the row brings its embed option and panel button in line
	// (the option stays on only while the panel is embedded or waits).
	void embedStateChanged();
	// The plug-in automated a parameter and the state read back differs from
	// the stored one; the row must store its line again. Emitted from the
	// idle read that follows the plug-in's call, never from inside that call.
	void automated();
	// The embedded panel asks for a new size.
	void sizeRequested(int width, int height);
	// chunkPermissionWarning() has a new answer for the current chunk.
	void chunkPermissionWarningChanged();
	void libraryPermissionWarningChanged();

private slots:
	void applyDialog();
	void onIdle();

private:
	// Loads the library synchronously and creates the instance unless one
	// exists; emits statusChanged. Only for a library that needs no file
	// system work (none selected, or held by this process already).
	void initPlugin();
	void applyLoadResult(PluginLoadQueue::Result load);
	// Runs after every requested load: the row refreshes, then whatever the
	// user asked for while it loaded happens.
	void finishLoad();
	void finishPendingReplacement();
	void openDialog(QWidget* dialogParent);
	// Embeds the panel into host (which the caller has shown) or takes it
	// out again. Returns embedded(): false when embedding failed, which is
	// reported through the status.
	bool setEmbedded(bool enable, QWidget* host);
	// Shows the host, embeds, and hides the host again when that failed.
	void applyEmbed(bool enable);
	void onAutomate();
	// Reads the instance's state; stores it and emits stateChanged when it
	// differs from the stored one (vstChunksEquivalent sets a ZIP state's
	// file times aside). A final accepted/closed-panel read keeps raw
	// non-parameter state even when a VST3 plug-in sent no parameter edit.
	void readBack(bool forceRawState = false);
	bool readAndStoreState(bool automated, bool forceRawState = false, bool announce = true);
	bool embedPlugin(QWidget* host);
	void releasePanelProcessing();
	void markPanelOpen();
	void clearPanelMarker();
	void reportSkippedPanelRestore();
	void setLoadFailed();
	void reportPanelCrash();

	void checkLibraryAccess();
	LibraryAccessProbe libraryAccess;
	Row row;
	std::shared_ptr<VSTPluginLibrary> pluginLibrary;
	VSTPluginInstancePtr effect;
	vst::FaultKey loadedKey;
	std::wstring currentChunkData;
	std::unordered_map<std::wstring, float> currentParamMap;
	VstPanelReadback readback;
	Status currentStatus;
	bool isEmbedded = false;
	// A leftover marker suppresses only the saved automatic restore. Once a
	// panel opens, its marker remains until that panel closes normally.
	bool skipAutomaticPanelOpen = false;
	bool panelMarkerOpen = false;
	QString markedPanelLibrary;
	VSTPluginInstance::ProcessingLease panelProcessing;
	VSTPluginFilterGUIDialog* activeDialog = nullptr;
	bool autoApply = true;
	// True while the stored state is being written to the instance; an
	// automate call that arrives meanwhile is the plug-in answering that
	// write, not an edit.
	bool writingState = false;
	// The read an automate call asked for, which onIdle makes.
	VSTAutomatedRead automatedRead;
	unsigned loadGeneration = 0;
	VSTPanelIntent intent;
	QWidget* embedHost = nullptr;
	// The embedded panel's top-level window, watched for scale changes, and
	// the device pixel ratio the panel was last laid out at.
	QPointer<QWidget> scaleWatchWindow;
	double embeddedScale = 1.0;
	std::function<void(bool shown)> showEmbedHost;
	QPointer<QWidget> pendingDialogParent;
	bool replacementPending = false;
	int replacementOldId = 0;
	// The replaced library's file name: all there is to know a plug-in by when
	// its file was missing and it never said its ID.
	QString replacementOldFile;
	// finishPendingReplacement found another plug-in; finishLoad announces it.
	bool newPluginLanded = false;
	QElapsedTimer lastReadTimer;
	// The chunk scan's last answer and the chunk it was for, and the chunk a
	// scan was last started for while it runs (chunkPermissionWarning).
	QString chunkWarning;
	std::wstring chunkWarningChunk;
	bool chunkWarningKnown = false;
	std::wstring chunkScanChunk;
	bool chunkScanRunning = false;
	// Declared after effect on purpose: reverse member destruction stops the
	// pump before the instance it feeds goes away.
	PanelPreviewFeeder previewFeeder;
};

// Widget-free so the card and EditorLogicTests use the same negotiation.
template<class EndIfDetached>
void negotiateVstCardBuses(VSTPluginInstance* effect, VSTBusFacts& facts,
	const std::optional<VST3BusContract>& contract, const std::vector<std::wstring>& channelNames,
	const EndIfDetached& endIfDetached)
{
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
	if (endIfDetached())
	{
		// audit #669 TD-90: statusChanged refreshes the card synchronously.
		// This outer refresh must not restore the stale loaded verdict.
		facts.instanceLoaded = false;
		facts.isVST3 = false;
		return;
	}
	if (facts.accepted && facts.anyAuto())
	{
		facts.negotiatedInput = result.inputLayout;
		facts.negotiatedOutput = result.outputLayout;
		facts.negotiatedInputChannels = result.inputs;
		facts.negotiatedOutputChannels = result.outputs;
	}
}
