/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Logic ported from Editor/guis/VSTPluginFilterGUI.cpp (Copyright (C) 2017
	Jonas Thedering) into a card-native layout; the plugin session and the
	row document it now shares with that row live in VSTPluginSession and
	VSTRowDocument. store()/parse round-trip verified lossless by
	--selftest-vst. See VSTCardEditor.h for the presentation.
*/

#include "Editor/phone/PhoneLayout.h"
#ifndef Q_OS_WIN
#include "Editor/phone/VstPluginSheet.h"
#include "Editor/widgets/cards/VstPluginLibrary.h"
#endif
#include "VSTCardEditor.h"

#include <algorithm>

#include <QAction>
#include <QDir>
#include <QFrame>
#include <QHBoxLayout>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

#include "services/security/ConfigPathPolicy.h"
#include "filters/VSTPluginCommand.h"

#include "Editor/helpers/GUIHelper.h"
#include "Editor/FilterTable.h"
#include "Editor/SkinManager.h"
#include "Editor/skins/ISkin.h"
#include "Editor/MainWindow.h"
#include "ReferenceCardView.h"
#include "FileReferenceController.h"
#include "VSTBusStrip.h"
#include "VSTBusVerdict.h"
#include "VSTSlotFillBlock.h"
#include "VSTSlotFillRail.h"

using std::shared_ptr;
using std::unordered_map;
using std::wstring;

#ifdef Q_OS_WIN
VSTCardEditor::VSTCardEditor(shared_ptr<VSTPluginLibrary> library, const wstring& chunkData,
	const unordered_map<wstring, float>& paramMap, bool stereoInput,
	const std::optional<VST3BusContract>& busContract,
	std::vector<std::wstring> deviceChannelNames, FilterTable* filterTable, QWidget* parent,
	std::vector<std::wstring> inputChannels, std::vector<std::wstring> outputChannels)
	: VSTCardEditor(makeVstCardBackend(VstCardBackend::Row::Card, std::move(library), chunkData, paramMap),
		stereoInput, busContract, std::move(deviceChannelNames), filterTable, parent,
		std::move(inputChannels), std::move(outputChannels))
{
}
#endif

VSTCardEditor::VSTCardEditor(std::unique_ptr<VstCardBackend> backend, bool stereoInput,
	const std::optional<VST3BusContract>& busContract,
	std::vector<std::wstring> deviceChannelNames, FilterTable* filterTable, QWidget* parent,
	std::vector<std::wstring> inputChannels, std::vector<std::wstring> outputChannels)
	: IFilterGUI(parent),
	document(busContract, stereoInput, std::move(inputChannels), std::move(outputChannels)),
	session(std::move(backend)),
	deviceChannelNames(std::move(deviceChannelNames)),
	filterTable(filterTable)
{
	setObjectName(QStringLiteral("VSTCardEditor"));
	setAttribute(Qt::WA_StyledBackground, true);

	QVBoxLayout* root = new QVBoxLayout(this);
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(6);

	view = SkinManager::instance()->createReferenceCardView(ReferenceCardKind::Vst, this);
	rowBody.reference = view;
	// DAW slot grammar: the device identity opens the panel.
	connect(view, SIGNAL(nameActivated()), this, SLOT(openPanel()));
	connect(view, SIGNAL(pathCommitted(QString)), this, SLOT(pathCommitted(QString)));
	root->addWidget(view);

	const SkinTokens& tokens = SkinManager::instance()->tokens();
	const QColor actionColor(tokens.text);

	selectButton = new QToolButton(view);
	selectButton->setObjectName(QStringLiteral("FilterCardIconButton"));
	selectButton->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/folder-open.svg"), actionColor, 18));
	connect(selectButton, SIGNAL(clicked()), this, SLOT(selectFile()));
	view->addActionButton(ReferenceCardView::ActionRole::Browse, selectButton);

	// The remedy for a library the audio service cannot read: copy it into
	// the config directory, which the installer ACLs for LOCAL SERVICE and
	// which survives Velopack updates (the install dir's VSTPlugins does
	// not). Shown only when the readability probe fails - unlike the
	// convolution card, a readable plugin is never offered for import,
	// because plugin binaries are machine-installed dependencies
	// (ConfigDependencyScanner::scan keeps config imports external; this
	// button explicitly imports the library, including a whole VST3 bundle).
	importButton = new QToolButton(view);
	importButton->setObjectName(QStringLiteral("FilterCardIconButton"));
	importButton->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/import.svg"), actionColor, 18));
	importButton->setToolTip(tr("Copy the library into the config directory so the audio service can read it"));
	importButton->setVisible(false);
	connect(importButton, SIGNAL(clicked()), this, SLOT(importToConfig()));
	view->addActionButton(ReferenceCardView::ActionRole::Import, importButton);

	// A phone shows the plug-in's parameters as a sheet (VstParameterPanel.h)
	// when the backend can reach them; the desktop's Open panel stays hidden
	// there (ReferenceCardView::setPhoneWidth), unless the backend can show the
	// plug-in's own editor (VstCardBackend::editorAvailable).
	if (PhoneLayout::active())
	{
		parametersButton = new QPushButton(tr("Parameters"), view);
		parametersButton->setObjectName(QStringLiteral("VSTCardParametersButton"));
		parametersButton->setVisible(false);
		connect(parametersButton, &QPushButton::clicked, this, &VSTCardEditor::openParameters);
		view->addActionButton(ReferenceCardView::ActionRole::Parameters, parametersButton);
	}

	openPanelButton = new QPushButton(tr("Open panel"), view);
	openPanelButton->setObjectName(QStringLiteral("VSTCardPanelButton"));
	connect(openPanelButton, SIGNAL(clicked()), this, SLOT(panelButtonClicked()));
	view->addActionButton(ReferenceCardView::ActionRole::OpenPanel, openPanelButton);

	optionsButton = new QToolButton(view);
	optionsButton->setObjectName(QStringLiteral("FilterCardIconButton"));
	optionsButton->setText(QStringLiteral("..."));
	optionsButton->setPopupMode(QToolButton::InstantPopup);
	QMenu* menu = new QMenu(optionsButton);
	menu->setToolTipsVisible(true);
	embedAction = menu->addAction(tr("Embed panel in card"));
	embedAction->setObjectName(QStringLiteral("VSTCardEmbedAction"));
	embedAction->setCheckable(true);
	connect(embedAction, SIGNAL(toggled(bool)), this, SLOT(embedToggled(bool)));
	// The repair affordance for saved layout keys: the way to a bare Auto
	// line, and the answer to stale keys on a module that loaded as VST2.
	removeBusAction = menu->addAction(tr("Remove Input/Output layouts"));
	removeBusAction->setToolTip(tr("Deletes the saved VST3 bus layouts from this line."));
	removeBusAction->setEnabled(false);
	connect(removeBusAction, SIGNAL(triggered()), this, SLOT(removeBusLayouts()));
	// The way back from an explicit channel fill to the engine's implicit
	// first-channels default (an identity-looking fill is NOT the same
	// thing: it changes the untargeted channels' passthrough).
	removeFillAction = menu->addAction(tr("Remove channel fill"));
	removeFillAction->setToolTip(tr("Deletes the saved per-slot channel lists from this line."));
	removeFillAction->setEnabled(false);
	connect(removeFillAction, SIGNAL(triggered()), this, SLOT(removeChannelFill()));
	optionsButton->setMenu(menu);
	view->addActionButton(ReferenceCardView::ActionRole::Options, optionsButton);

	// No in-body path pencil: it duplicated the header's raw-line editor and
	// read as "edit this plugin". Browse is the path affordance here.

	// The bus instrument mounts beside the plugin identity (the view decides
	// where exactly); the card is wide, so the contract lives in the row's
	// horizontal slack instead of a stacked extra row.
	busStrip = new VSTBusStrip(view);
	busStrip->setBusLayouts(document.bus().input(), document.bus().output());
	connect(busStrip, &VSTBusStrip::busLayoutsPicked, this, &VSTCardEditor::busLayoutsPicked);
	view->placeBusStrip(busStrip);

	// The channel fill, mounted the way the skin arranges it
	// (ISkin::vstSlotFillArrangement; a skin switch rebuilds the row, so the
	// answer is read once). Split: the rails sandwich the reference body
	// inside the card, the input rail under the row header, the output rail
	// under the body. Joined: one block, added below everything else the
	// card says, because the fill is auxiliary to the plugin. Either way
	// presence follows the contract (an Auto side has no row) and the fold
	// latch only exists while both sides do.
	if (SkinManager::instance()->vstSlotFillArrangement() == VstSlotFillArrangement::JoinedBlockBelowBody)
	{
		fillBlock = new VSTSlotFillBlock(this);
		connect(fillBlock, &VSTSlotFillBlock::slotPicked, this,
			[this](bool output, int slot, const QString& value) { fillSlotPicked(slot, value, output); });
		connect(fillBlock, &VSTSlotFillBlock::latchToggled, this, &VSTCardEditor::fillLatchToggled);
	}
	else
	{
		inputRail = new VSTSlotFillRail(false, this);
		connect(inputRail, &VSTSlotFillRail::slotPicked, this,
			[this](int slot, const QString& value) { fillSlotPicked(slot, value, false); });
		connect(inputRail, &VSTSlotFillRail::latchToggled, this, &VSTCardEditor::fillLatchToggled);
		root->insertWidget(0, inputRail);
		outputRail = new VSTSlotFillRail(true, this);
		connect(outputRail, &VSTSlotFillRail::slotPicked, this,
			[this](int slot, const QString& value) { fillSlotPicked(slot, value, true); });
		root->insertWidget(root->indexOf(view) + 1, outputRail);
	}
	document.setSelectedChannels(this->deviceChannelNames);
	document.setNamesInScope(this->deviceChannelNames);
	fillCollapsed = document.fill().inputFill().empty() && document.fill().outputFill().empty();

	frame = new QFrame(this);
	frame->setObjectName(QStringLiteral("VSTCardEmbedFrame"));
	frame->setFrameShape(QFrame::StyledPanel);
	frame->setVisible(false);
	root->addWidget(frame);

	warningTextEdit = new QPlainTextEdit(this);
	warningTextEdit->setObjectName(QStringLiteral("VSTCardWarning"));
	warningTextEdit->setReadOnly(true);
	warningTextEdit->setVisible(false);
	root->addWidget(warningTextEdit);
	if (fillBlock != nullptr)
		root->addWidget(fillBlock);

	reference = new FileReferenceController(ReferenceCardKind::Vst,
		FileReferenceController::displayPathForLibrary(session->libraryPath(),
			session->defaultPluginsDirectory()), this);

	// Let the active skin decorate this VST body (the row is recreated on
	// skin switches, so construction is the only moment needed).
	CommandRowInfo rowInfo;
	rowInfo.type = filterCardKindType(FilterCardKind::Vst);
	rowInfo.command = QStringLiteral("vstplugin");
	SkinManager::instance()->prepareCommandRow(rowInfo, nullptr, nullptr, this);

	// The card draws what the session reports; the session never touches
	// the card's widgets beyond the embed host it is handed.
	connect(session.get(), &VstCardBackend::statusChanged, this, [this] {
		// audit #669 TD-90: a panel fault can unload the instance without a loadFinished.
		if (!session->loaded() && session->status().critical)
			updateBusControls();
		updateReferenceState();
	});
	connect(session.get(), &VstCardBackend::loadFinished, this, &VSTCardEditor::pluginLoadFinished);
	connect(session.get(), &VstCardBackend::newPluginLoaded, this, &VSTCardEditor::newPluginLoaded);
	connect(session.get(), &VstCardBackend::stateChanged, this, &VSTCardEditor::pluginStateChanged);
	connect(session.get(), &VstCardBackend::automated, this, &VSTCardEditor::pluginStateChanged);
	connect(session.get(), &VstCardBackend::embedStateChanged, this, &VSTCardEditor::embedStateChanged);
	// The chunk scan answers from the background probe thread (audit #467 TD-59).
	connect(session.get(), &VstCardBackend::chunkPermissionWarningChanged,
		this, &VSTCardEditor::updatePermissionWarning);
	connect(session.get(), &VstCardBackend::sizeRequested, this, [this](int w, int h) {
		frame->setFixedSize(w, h);
	});
	session->setEmbedHost(frame, [this](bool shown) { frame->setVisible(shown); });

	updateBusControls();
	updateFillRails();
	updateReferenceState();
	updatePermissionWarning();
}

VSTCardEditor::~VSTCardEditor()
{
	if (session->loaded() && session->embedded())
		embedToggled(false);
}

void VSTCardEditor::store(QString& command, QString& parameters)
{
	command = "VSTPlugin";

	QString relativePath = reference->writtenPath();

	if (relativePath.contains(" "))
		relativePath = "\"" + relativePath + "\"";
	parameters = "Library " + relativePath;

	// The Library token stays here for its QDir-based path resolution; the
	// body (paired Input/Output, then state) comes from the shared serializer,
	// so this card and the legacy row emit the same grammar. A legacy
	// StereoInput flag left this line as the equivalent Input Stereo / Output
	// Auto contract when the card opened (VSTBusModel); it is never emitted
	// again. The frozen legacy row keeps writing it losslessly.
	VSTPluginCommand cmd;
	cmd.chunkData = session->chunkData();
	cmd.paramMap = session->paramMap();
	cmd.stereoInput = false;
	if (document.bus().contract())
	{
		cmd.busContract = *document.bus().contract();
		cmd.hasBusContract = true;
		cmd.inputChannels = document.fill().inputFill();
		cmd.outputChannels = document.fill().outputFill();
	}
	parameters += QString::fromStdWString(cmd.serialize());
}

void VSTCardEditor::busLayoutsPicked(VST3BusLayout input, VST3BusLayout output)
{
	if (document.bus().contract() && document.bus().input() == input && document.bus().output() == output)
		return;
	document.setLayouts(input, output);
	updateBusControls();
	updateFillRails();
	updateReferenceState();
	updateModel();
}

void VSTCardEditor::removeBusLayouts()
{
	if (!document.bus().contract())
		return;
	document.clearLayouts();
	updateBusControls();
	updateFillRails();
	updateReferenceState();
	updateModel();
}

void VSTCardEditor::fillSlotPicked(int slot, const QString& value, bool output)
{
	document.pickSlot(output, slot, value.toStdWString());
	updateFillRails();
	updateModel();
}

void VSTCardEditor::fillLatchToggled()
{
	fillCollapsed = !fillCollapsed;
	fillCollapsedFromPrefs = true;
	updateFillRails();
}

void VSTCardEditor::removeChannelFill()
{
	if (document.fill().inputFill().empty() && document.fill().outputFill().empty())
		return;
	document.clearFill();
	updateFillRails();
	updateModel();
}

void VSTCardEditor::setChannelFlow(const ChannelFlowAtLine& flow)
{
	document.setSelectedChannels(flow.selected);
	document.setNamesInScope(flow.namesInScope);
	updateFillRails();
}

void VSTCardEditor::updateFillRails()
{
	const VSTSlotFillModel& fillModel = document.fill();

	const bool latchPresent = fillModel.latchPresent();
	// A single rail never folds; the latch quietly disappears with it.
	if (!latchPresent)
		fillCollapsed = false;

	QStringList choices;
	for (const std::wstring& name : fillModel.selectedChannels())
		choices.append(QString::fromStdWString(name));

	const auto cellsOf = [&fillModel](bool output) {
			QList<VSTSlotFillRail::CellData> cells;
			if (!fillModel.railPresent(output))
				return cells;
			const int count = fillModel.slotCount(output);
			for (int slot = 0; slot < count; slot++)
			{
				VSTSlotFillRail::CellData cell;
				cell.role = QString::fromStdWString(fillModel.slotRole(output, slot));
				cell.value = QString::fromStdWString(fillModel.slotValue(output, slot));
				cell.silent = fillModel.slotSilent(output, slot);
				cell.defaulted = fillModel.sideDefaulted(output);
				cell.missing = fillModel.slotChannelMissing(output, slot);
				cells.append(cell);
			}
			return cells;
		};

	if (fillBlock != nullptr)
	{
		fillBlock->setChannelChoices(choices);
		fillBlock->setLatchPresent(latchPresent);
		fillBlock->setCollapsed(fillCollapsed);
		fillBlock->setRows(cellsOf(false), cellsOf(true));
		fillBlock->setVisible(fillModel.railPresent(false) || fillModel.railPresent(true));
	}
	else
	{
		for (VSTSlotFillRail* rail : {inputRail, outputRail})
		{
			const bool output = rail == outputRail;
			rail->setChannelChoices(choices);
			rail->setCells(cellsOf(output));
			rail->setCollapsed(fillCollapsed);
		}
		inputRail->setLatchVisible(latchPresent);
		inputRail->setVisible(fillModel.railPresent(false));
		outputRail->setVisible(fillModel.railPresent(true) && !fillCollapsed);
	}

	if (removeFillAction != nullptr)
		removeFillAction->setEnabled(!fillModel.inputFill().empty() || !fillModel.outputFill().empty());
}

void VSTCardEditor::loadPreferences(const QVariantMap& prefs)
{
	session->setAutoApplyDialog(prefs.value("autoApplyDialog", true).toBool());

	if (prefs.contains("slotFillCollapsed"))
	{
		fillCollapsed = prefs.value("slotFillCollapsed").toBool();
		fillCollapsedFromPrefs = true;
		updateFillRails();
	}

	if (session->panelsAvailable() && prefs.value("embed").toBool())
		embedAction->setChecked(true);   // embedToggled requests the load before embedding.
	else
		session->requestPlugin();
	updateBusControls();
	updateReferenceState();
}

void VSTCardEditor::storePreferences(QVariantMap& prefs)
{
	prefs.insert("embed", embedAction->isChecked());
	prefs.insert("autoApplyDialog", session->autoApplyDialog());
	// Only a fold the user actually chose is worth remembering; the default
	// (collapsed while both sides are implicit) re-derives on load.
	if (fillCollapsedFromPrefs)
		prefs.insert("slotFillCollapsed", fillCollapsed);
}

#ifdef Q_OS_WIN
const VSTPluginSession* VSTCardEditor::pluginSession() const
{
	return session->windowsSession();
}

#endif

void VSTCardEditor::openPanel()
{
	// Where another process shows the plug-in's own editor, that is the panel.
	if (session->editorAvailable() && session->requestEditor(this))
		return;
	openParameters();
}

void VSTCardEditor::openParameters()
{
	// A dialog that waits for the library's load leaves the card showing the
	// loading state meanwhile.
	if (session->requestPanel(this))
	{
		updateBusControls();
		updateReferenceState();
	}
}

void VSTCardEditor::pluginLoadFinished()
{
	updateBusControls();
	updateReferenceState();
}

// The session stores the line and announces the finished load right after
// this, which draws what is decided here.
void VSTCardEditor::newPluginLoaded(VST3BusWidths defaults)
{
	document.pluginReplaced();
	if (!document.bus().contract() && defaults.spreadsStereo())
	{
		// The default says what the plug-in is, the negotiation whether it fits
		// here: with the channels selected at this row, as the engine counts an
		// Auto side. Without more than two there is nothing to spread into, and
		// a plug-in that turns the layouts down stays on Auto, where it still
		// runs.
		const VST3BusContract upmixer = VSTBusModel::upmixerContract();
		VSTBusFacts facts;
		facts.hasContract = true;
		facts.requestedInput = upmixer.input;
		facts.requestedOutput = upmixer.output;
		facts.instanceLoaded = true;
		facts.isVST3 = true;
		facts.embedded = session->embedded();
		session->negotiate(facts, upmixer, document.fill().selectedChannels());
		if (facts.spreadsStereo())
			document.startAsUpmixer();
	}
	updateFillRails();
}

void VSTCardEditor::pluginStateChanged()
{
	updateModel();
	updatePermissionWarning();
}

// Map the library / plugin lifecycle onto the reference-card state: the
// loaded plugin's display name first, the file name as the fallback identity,
// the broken library as the missing transition with Locate as recovery.
void VSTCardEditor::updateReferenceState()
{
	const QScopedValueRollback<bool> updating(updatingReferenceState, true);
	const VstCardBackend::Status status = session->status();
	// A plug-in the phone runs without listing its parameters (one built for
	// Windows): the backend says so in a quiet, non-critical status. The
	// desktop backends never leave such a status beside an unloaded plug-in
	// (VstCardBackend.h); the desktop card stays as it was.
	const bool parametersUnavailable = PhoneLayout::active() && !session->loaded() && !status.critical
		&& !status.loading && !status.libraryMissing && !status.text.isEmpty();
	reference->setResolvedPath(session->libraryPath());
	ReferenceCardState state = reference->describe(tr("No plugin selected"));
	// Plugins routinely live in absolute system paths (Common Files\VST3);
	// the ABS portability hazard badge is noise on a VST slot.
	state.absolutePath = false;
	if (!reference->writtenPath().isEmpty())
	{
		// The loader's own finding that the library is not there settles the
		// question the presence probe is still asking.
		if (status.libraryMissing)
		{
			state.missing = true;
			state.checking = false;
			state.fullPath.clear();
		}
		// While the card checks whether the library exists (audit #467
		// TD-59), nothing that needs the file is offered.
		if (state.checking)
			state.nameClickable = false;
		else if (session->loaded())
		{
			// A .dll can host VST3 and a .vst3 bundle can still load as VST2;
			// the format badge speaks only after the loader established the
			// actual ABI (the extension is not format evidence, issue #216).
			state.formatBadge = session->isVST3()
				? QStringLiteral("VST3") : QStringLiteral("VST2");
			const QString pluginName = session->pluginName();
			if (!pluginName.trimmed().isEmpty())
				state.name = pluginName;
			state.nameClickable = true;
		}
		else if (!state.missing)
		{
			// A present library can be retried once the pending load finishes.
			state.nameClickable = (session->panelsAvailable() || session->editorAvailable()) && !status.loading;
			if (status.critical && !status.text.isEmpty())
			{
				state.statusText = status.text;
				state.statusSeverity = ReferenceCardState::Severity::Critical;
			}
			else if (parametersUnavailable)
			{
				// Information, not a fault: the plug-in plays; only its
				// parameters cannot be reached, so the name opens nothing but
				// the plug-in's own editor.
				state.statusText = status.text;
				state.statusSeverity = ReferenceCardState::Severity::None;
				state.nameClickable = session->editorAvailable();
			}
		}
	}

	// The audio service opens the library with LOCAL SERVICE's rights, not
	// the user's: a file under the user profile loads fine in the Editor and
	// still never loads during playback. The probe deliberately does not
	// require a loaded plugin instance - gated on one, the verdict appeared
	// when a panel opened and silently vanished on the next row rebuild,
	// which read as a phantom error.
	// The engine's location rule is judged too: a plug-in on a share loads
	// here and is refused there.
	// The question itself asks Windows for the file's location and security,
	// which blocks on a disconnected network drive, so it runs on the
	// background probe thread (audit #467 TD-59) once the library is known to
	// be there; the answer is kept for the library and configuration it was
	// asked about and draws the card again. Still independent of a loaded
	// instance, as above.
	bool offerImport = false;
	QString problem;
	if (!reference->writtenPath().isEmpty() && !state.missing && !state.checking)
	{
		const QString libraryPath = session->libraryPath();
		const QString configPath = filterTable != nullptr ? filterTable->getConfigPath() : QString();
		const QString question = libraryPath + QLatin1Char('\n') + configPath;
		if (audioServiceQuestion != question)
		{
			// The answer can come at once (nothing to probe, or the policy
			// skips the check); then it is read below instead of drawing the
			// card again from inside this pass.
			reference->askAudioService(libraryPath, configPath, [this, question](const QString& answer) {
				audioServiceQuestion = question;
				audioServiceAnswer = answer;
				if (!updatingReferenceState)
					updateReferenceState();
			});
		}
		if (audioServiceQuestion == question)
			problem = audioServiceAnswer;
	}
	else if (!state.checking)
	{
		reference->askNothing();
	}
	if (!problem.isEmpty())
	{
		if (state.statusText.isEmpty())
		{
			state.statusText = problem;
			state.statusSeverity = ReferenceCardState::Severity::Critical;
		}
		offerImport = filterTable != nullptr;
	}
	importButton->setVisible(offerImport);

	// The bus contract's long-form message rides the card's status line;
	// a load error already occupying it stays the more urgent fact.
	if (state.statusText.isEmpty() && !busVerdict.statusText.isEmpty())
	{
		state.statusText = busVerdict.statusText;
		state.statusSeverity = busVerdict.statusSeverity;
	}

	if (state.statusText.isEmpty() && status.loading)
	{
		state.statusText = tr("Loading plugin...");
		state.statusSeverity = ReferenceCardState::Severity::None;
	}

	const bool locate = state.missing && !reference->writtenPath().isEmpty();
	selectButton->setText(locate ? tr("Locate...") : QString());
	selectButton->setToolTip(locate ? tr("Locate the missing plugin library") : tr("Select VST plugin"));
	openPanelButton->setEnabled(!state.missing && !state.checking && !reference->writtenPath().isEmpty()
		&& (session->panelsAvailable() || session->editorAvailable()) && !session->loading());
	view->setPhonePanelOffered(!state.missing && !state.checking && session->editorAvailable() && !session->loading());
	embedAction->setEnabled(session->panelsAvailable());
	// The phone's Parameters action exists only while the parameters can be
	// reached.
	if (parametersButton != nullptr)
		parametersButton->setVisible(!state.missing && !state.checking && session->panelsAvailable()
			&& !session->loading() && !parametersUnavailable);

	view->setState(state);
	if (state.checking)
		reference->askPresence([this]() { updateReferenceState(); });
}

namespace
{
VstBusFrameState::Tone frameTone(VSTBusVerdict::Tone tone)
{
	switch (tone)
	{
	case VSTBusVerdict::Tone::Success:
		return VstBusFrameState::Tone::Success;
	case VSTBusVerdict::Tone::Warning:
		return VstBusFrameState::Tone::Warning;
	case VSTBusVerdict::Tone::Critical:
		return VstBusFrameState::Tone::Critical;
	case VSTBusVerdict::Tone::Neutral:
		break;
	}
	return VstBusFrameState::Tone::Neutral;
}
}

// The bus instrument: gathers the facts VSTBusVerdict decides on (probing
// the negotiation on the editor's own instance where the table needs it)
// and draws the verdict on the strip. Call before updateReferenceState -
// the status line and the strip's visibility feed the view's state pass.
void VSTCardEditor::updateBusControls()
{
	const VSTBusModel& busModel = document.bus();

	removeBusAction->setEnabled(busModel.contract().has_value());
	busStrip->setBusLayouts(busModel.input(), busModel.output());

	VSTBusFacts facts;
	facts.hasContract = busModel.contract().has_value();
	facts.requestedInput = busModel.input();
	facts.requestedOutput = busModel.output();
	facts.migratedLegacyStereoInput = busModel.migratedLegacyStereoInput();
	facts.startedAsUpmixer = busModel.startedAsUpmixer();
	facts.instanceLoaded = session->loaded();
	facts.isVST3 = session->loaded() && session->isVST3();
	facts.embedded = session->embedded();
	session->negotiate(facts, busModel.contract(), deviceChannelNames);

	busVerdict = VSTBusVerdict::describe(facts);
	// A strip whose selectors cannot be used is the skin's to keep or drop
	// (ISkin::showsUnusableVstBusStrip).
	const bool stripShown = busVerdict.stripVisible
		&& (busVerdict.selectorsEnabled || SkinManager::instance()->showsUnusableVstBusStrip());
	busStrip->setVisible(stripShown);
	if (!stripShown)
		return;
	busStrip->setSelectorsEnabled(busVerdict.selectorsEnabled, busVerdict.selectorsDisabledReason);
	if (busVerdict.readout == VSTBusVerdict::Readout::Single)
		busStrip->setVerdict(busVerdict.verdictText, frameTone(busVerdict.tone));
	else if (busVerdict.readout == VSTBusVerdict::Readout::Pair)
		busStrip->setVerdictPair(busVerdict.verdictInput, busVerdict.verdictOutput, frameTone(busVerdict.tone));
}

void VSTCardEditor::pathCommitted(const QString& text)
{
	reference->setWrittenPath(text);
	// The user picked or typed the library (an import lands here too): ask
	// the audio service again even for the same path.
	audioServiceQuestion.clear();
	if (session->libraryDiffers(text))
		session->replaceLibrary(text);
	updateBusControls();
	updateReferenceState();
}

void VSTCardEditor::selectFile()
{
	// A phone loads plug-ins only from the application's own folder: Locate
	// lists it, with an import from the phone's storage. The library exists
	// in the POSIX builds only (VstPluginLibrary.h).
#ifndef Q_OS_WIN
	if (PhoneLayout::active())
	{
		if (VstPluginLibrary* library = vstPluginLibrary())
		{
			const QPointer<VSTCardEditor> self(this);
			openVstPluginSheet(this, library, session->libraryPath(), [self](const QString& path) {
				if (self == nullptr)
					return;
				const QString pluginsDirectory = self->session->defaultPluginsDirectory();
				self->reference->adoptChosenFile(path, QDir(pluginsDirectory).absolutePath());
				self->pathCommitted(self->reference->writtenPath());
			});
			return;
		}
	}
#endif
	const QString pluginsDirectory = session->defaultPluginsDirectory();
	const QString absolutePath = FileReferenceController::chooseVstLibrary(this,
		tr("Select VST plugin"), tr("VST plugins (*.dll *.vst3)"), reference->writtenPath(),
		pluginsDirectory, /*skinned=*/ true);
	if (!absolutePath.isEmpty())
	{
		reference->adoptChosenFile(absolutePath, QDir(pluginsDirectory).absolutePath());
		pathCommitted(reference->writtenPath());
	}
}

void VSTCardEditor::importToConfig()
{
	if (filterTable == nullptr)
		return;

	reference->setResolvedPath(session->libraryPath());
	if (!reference->importIntoConfig(this, filterTable->getConfigPath(), /*pluginLibrary=*/ true))
		return;

	// The engine resolves relative Library references against the install
	// VSTPlugins directory, not the config directory, so the imported copy
	// has to be written by its absolute path. pathCommitted reloads the
	// library from the copy and re-runs the readability verdict.
	pathCommitted(QDir::toNativeSeparators(reference->resolvedPath()));
}

void VSTCardEditor::panelButtonClicked()
{
	// One visible button owns the panel either way: it opens the dialog while
	// nothing is embedded, and closes the embedded panel otherwise. The
	// options-menu checkbox stays in sync because closing goes through it.
	if (embedAction->isChecked())
		embedAction->setChecked(false);
	else
		openPanel();
}

void VSTCardEditor::embedToggled(bool checked)
{
	session->requestEmbed(checked);
}

void VSTCardEditor::embedStateChanged()
{
	// A checked action without a live or waiting embed (plugin missing, or
	// crashed while opening the panel) would leave the card claiming a panel
	// it does not show; drop the check so the button reads "Open panel"
	// again.
	if (embedAction->isChecked() && !session->embedded() && !session->embedPending())
	{
		const QSignalBlocker blocker(embedAction);
		embedAction->setChecked(false);
	}

	// The button stays visible while embedded - it is the way out. Hiding it
	// left the embed removable only through the options menu, which read as
	// "the panel cannot be closed".
	openPanelButton->setText(session->embedded() ? tr("Close panel") : tr("Open panel"));

	// The strip locks while the panel is embedded and unlocks with it.
	updateBusControls();
	updateReferenceState();
}

// The chunk-referenced-files warning. The library's own readability verdict
// lives on the reference card's status line (updateReferenceState), where it
// is computed from the path alone; this one scans the saved plugin state and
// so needs only the chunk data, never a loaded plugin instance
// (VSTPluginSession::chunkPermissionWarning).
void VSTCardEditor::updatePermissionWarning()
{
	const QString text = session->chunkPermissionWarning();

	if (text.isEmpty())
	{
		warningTextEdit->setVisible(false);
		warningTextEdit->setPlainText("");
	}
	else
	{
		warningTextEdit->setPlainText(text);
		QSize textSize = warningTextEdit->fontMetrics().size(0, text);
		warningTextEdit->setFixedSize(textSize + QSize(40, 15));
		warningTextEdit->setVisible(true);
	}
}

#include <unordered_map>
#include <vector>

#include "FilterCardEditorRegistry.h"


REGISTER_FILTER_CARD_EDITOR(VSTPlugin, [](FilterTable* filterTable, const QString&, const QString& parameters) -> IFilterGUI* {
	// Parse straight into the shared command struct, like the legacy row's
	// factory: the engine's exact grammar without building (and destroying)
	// a VSTPluginFilter, and no plugin binary is loaded here - getInstance
	// only returns the cached library object. A line the engine's factory
	// would refuse (a malformed contract, no library, a library path the
	// config path policy does not open) still opens an empty card, as it did
	// when this path went through the factory. The store()/parse round-trip
	// is verified lossless (--selftest-vst).
	const VSTPluginCommand cmd = VSTPluginCommand::parse(parameters.toStdWString());
	std::wstring refusal;
	const bool usable = cmd.valid && !cmd.libraryPath.empty()
		&& ConfigPathPolicy::allowsOpen(cmd.libraryPath, L"", refusal);
	std::vector<std::wstring> deviceChannels;
	if (filterTable != nullptr)
		deviceChannels = filterTable->getChannelNames();
	VSTCardEditor* editor;
	if (usable)
	{
		// The factory keeps the contract for parser-only callers and drops
		// the StereoInput flag with it (the parser rejects the two together).
		const std::optional<VST3BusContract> busContract = cmd.hasBusContract
			? std::optional<VST3BusContract>(cmd.busContract) : std::nullopt;
		editor = new VSTCardEditor(makeVstCardBackend(VstCardBackend::Row::Card, cmd.libraryPath, cmd.chunkData, cmd.paramMap),
			cmd.hasBusContract ? false : cmd.stereoInput, busContract,
			std::move(deviceChannels), filterTable, nullptr,
			cmd.hasBusContract ? cmd.inputChannels : std::vector<std::wstring>(),
			cmd.hasBusContract ? cmd.outputChannels : std::vector<std::wstring>());
	}
	else
	{
		editor = new VSTCardEditor(makeVstCardBackend(VstCardBackend::Row::Card, L"", L"", {}),
			false, std::nullopt, std::move(deviceChannels), filterTable);
	}
	return editor;
})
