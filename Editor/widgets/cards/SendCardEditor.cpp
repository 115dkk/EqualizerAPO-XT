/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/phone/PhoneReflow.h"
#include "Editor/phone/PhoneScroll.h"
#include "SendCardEditor.h"
#include "CardValidationMessage.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include <QComboBox>
#include <QGridLayout>
#include <QHash>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpacerItem>
#include <QToolButton>
#include <QVBoxLayout>

#include "audio/ChannelLayout.h"
#include "devices/AbstractAPOInfo.h"
#include "Editor/FilterTable.h"
#include "Editor/widgets/cards/BackgroundProbe.h"
#include "Editor/SkinManager.h"
#include "Editor/skins/ISkin.h"
#include "Editor/widgets/AudioKnob.h"
#include "Editor/widgets/EditableValue.h"
#include "Editor/widgets/SegmentedControl.h"
#include "Editor/widgets/routing/CopyRoutingAdapter.h"
#include "Editor/widgets/routing/IRoutingRenderer.h"
#include "Editor/widgets/routing/RoutingSectionHead.h"
#include "Editor/widgets/routing/RoutingViewScroll.h"
#include "runtime/ipc/SendRing.h"
#ifdef Q_OS_WIN
#include "services/audio/AudioFormatProbe.h"
#endif

namespace
{
// The knob sweeps the latency on a logarithmic scale, as the Delay knob
// does: the useful values crowd near the default (tens of milliseconds),
// and the ring's end is hundreds.
constexpr double KnobSteps = 1000.0;
constexpr double KnobMinimumMs = 1.0;

// The engine's default latency is two of its blocks, and its block is the
// audio engine's processing period, which the card asks Windows for
// (AudioFormatProbe, IAudioClient::GetDevicePeriod). Until the answer comes,
// and where Windows cannot be asked (an absent endpoint, the gallery's
// synthetic devices), the card assumes Windows' usual shared-mode period.
constexpr double AssumedPeriodMs = 10.0;
constexpr double FallbackSampleRate = 48000.0;

// Periods Windows reported this session, by endpoint GUID. A row is rebuilt
// on every skin switch and undo; the endpoint's period stays the same.
QHash<QString, double>& periodCache()
{
	static QHash<QString, double> cache;
	return cache;
}

QLabel* makeCaption(const QString& text, QWidget* parent)
{
	QLabel* caption = new QLabel(text, parent);
	caption->setObjectName(QStringLiteral("SendFieldCaption"));
	caption->setProperty("cardRole", QStringLiteral("fieldCaption"));
	return caption;
}

QString caption(const char* token, const QString& translated)
{
	return SkinManager::instance()->fieldCaption({ QString::fromLatin1(token), translated });
}

void appendOnce(std::vector<std::wstring>& list, const std::wstring& name)
{
	if (std::find(list.begin(), list.end(), name) == list.end())
		list.push_back(name);
}

int knobFromMs(double ms, double maximumMs)
{
	if (ms <= KnobMinimumMs)
		return 0;
	const double position = KnobSteps * std::log(ms / KnobMinimumMs) / std::log(maximumMs / KnobMinimumMs);
	return std::clamp(static_cast<int>(std::lround(position)), 0, static_cast<int>(KnobSteps));
}

double msFromKnob(int value, double maximumMs)
{
	return KnobMinimumMs * std::pow(maximumMs / KnobMinimumMs, value / KnobSteps);
}

QString number(double value, int decimals)
{
	return QLocale::c().toString(value, 'f', decimals);
}
}

SendCardEditor::SendCardEditor(FilterTable* filterTable, const QString& parameters, QWidget* parent)
	: IFilterGUI(parent), filterTable(filterTable)
{
	setObjectName(QStringLiteral("SendCardEditor"));
	setProperty("cardRole", QStringLiteral("root"));
	setAttribute(Qt::WA_StyledBackground, true);

	model.load(parameters);
	if (filterTable != nullptr)
	{
		const std::shared_ptr<AbstractAPOInfo> selected = filterTable->getSelectedDevice();
		if (selected != nullptr)
			ownSampleRate = selected->getSampleRate();
	}

	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->setContentsMargins(4, 2, 4, 2);
	layout->setSpacing(6);

	// The export module's head. Its caption stands where the channel
	// mapping's caption stands, after a space as wide as that section's fold
	// button, so the two section names line up.
	QHBoxLayout* moduleHead = new QHBoxLayout();
	moduleHead->setContentsMargins(0, 0, 0, 0);
	moduleHead->setSpacing(8);
	QToolButton* foldSpace = new QToolButton(this);
	foldSpace->setObjectName(QStringLiteral("FilterCardIconButton"));
	foldSpace->setProperty("headerAction", true);
	foldSpace->setProperty("routingSectionFold", true);
	foldSpace->setText(QStringLiteral("v"));
	foldSpace->setFocusPolicy(Qt::NoFocus);
	QSizePolicy keepSpace = foldSpace->sizePolicy();
	keepSpace.setRetainSizeWhenHidden(true);
	foldSpace->setSizePolicy(keepSpace);
	foldSpace->hide();
	moduleHead->addWidget(foldSpace);
	//: Head of the Send card's upper section: where the channels go and when.
	moduleHead->addWidget(makeCaption(caption("EXPORT MODULE", tr("Export module")), this));
	moduleHead->addStretch(1);
	layout->addLayout(moduleHead);

	// Two rows: where in the first, when in the second. The controls that
	// say how (mix or replace, wait or not) follow each row's own control in
	// one column. Everything stays at the left and the empty last column
	// takes the spare width: one setting must not send the eye to the card's
	// far edge and back, which is also why Modern rows moved their switches
	// to the left (maintainer's verdict, 2026-12-05).
	QGridLayout* fields = new QGridLayout();
	fields->setContentsMargins(0, 0, 0, 0);
	fields->setHorizontalSpacing(12);
	fields->setVerticalSpacing(8);
	fields->addItem(new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum), 0, 3);
	fields->setColumnStretch(3, 1);

	//: Caption in front of the Send card's endpoint picker.
	QLabel* toCaption = makeCaption(caption("EXPORT TO", tr("Export to")), this);
	fields->addWidget(toCaption, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
	targetCombo = new QComboBox(this);
	rowBody.sendTarget = targetCombo;
	targetCombo->setObjectName(QStringLiteral("SendTargetCombo"));
	targetCombo->setToolTip(tr("The playback endpoint that receives these channels"));
	// As wide as the latency controls under it, not as wide as the longest
	// endpoint name or the card.
	targetCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	targetCombo->setMinimumContentsLength(24);
	targetCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	connect(targetCombo, &QComboBox::activated, this, &SendCardEditor::targetChosen);
	fields->addWidget(targetCombo, 0, 1, Qt::AlignVCenter);

	modeSegment = new SegmentedControl(this);
	modeSegment->setObjectName(QStringLiteral("SendModeSegment"));
	modeSegment->setLabels({ tr("Mix"), tr("Replace") });
	modeSegment->setToolTip(tr("Whether the received channels are added to what the endpoint already plays, or take its place"));
	connect(modeSegment, &SegmentedControl::currentIndexChanged, this, &SendCardEditor::modeChosen);
	fields->addWidget(modeSegment, 0, 2, Qt::AlignLeft | Qt::AlignVCenter);

	//: Caption in front of the Send card's latency knob.
	QLabel* latencyCaption = makeCaption(caption("LATENCY", tr("Latency")), this);
	fields->addWidget(latencyCaption, 1, 0, Qt::AlignLeft | Qt::AlignVCenter);

	// The knob, its value, and the default under it. A widget rather than
	// a nested layout so a phone can move it whole.
	QWidget* latencyBlock = new QWidget(this);
	latencyBlock->setObjectName(QStringLiteral("SendLatencyBlock"));
	latencyBlock->setStyleSheet(QStringLiteral("#SendLatencyBlock { background: transparent; }"));
	QHBoxLayout* latencyRow = new QHBoxLayout(latencyBlock);
	latencyRow->setContentsMargins(0, 0, 0, 0);
	latencyRow->setSpacing(14);
	latencyKnob = new AudioKnob(latencyBlock);
	latencyKnob->setObjectName(QStringLiteral("SendLatencyKnob"));
	latencyKnob->setRange(0, static_cast<int>(KnobSteps));
	latencyKnob->setSingleStep(1);
	latencyKnob->setPageStep(10);
	// The knob keeps its size; on a narrow card the value window gives way.
	latencyKnob->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	latencyKnob->setToolTip(tr("How far the receiving endpoint plays behind this one. Raise it if the log reports underruns. Double-click for the default."));
	connect(latencyKnob, &AudioKnob::valueChanged, this, &SendCardEditor::latencyTurned);
	connect(latencyKnob, &AudioKnob::resetRequested, this, &SendCardEditor::latencyReset);
	latencyRow->addWidget(latencyKnob, 0, Qt::AlignVCenter);
	// The default is printed under the value window, inside the knob's
	// height, so it costs the row neither width nor height.
	QVBoxLayout* valueColumn = new QVBoxLayout();
	valueColumn->setContentsMargins(0, 0, 0, 0);
	valueColumn->setSpacing(4);
	valueColumn->addStretch(1);
	latencyValue = new EditableValue(latencyBlock);
	latencyValue->setObjectName(QStringLiteral("SendLatencyValue"));
	connect(latencyValue, &EditableValue::valueChanged, this, &SendCardEditor::latencyTyped);
	valueColumn->addWidget(latencyValue);
	latencyDefault = new QLabel(latencyBlock);
	latencyDefault->setObjectName(QStringLiteral("SendLatencyDefault"));
	valueColumn->addWidget(latencyDefault);
	valueColumn->addStretch(1);
	latencyRow->addLayout(valueColumn);
	latencyRow->addStretch(1);
	fields->addWidget(latencyBlock, 1, 1, Qt::AlignVCenter);

	syncButton = new QToolButton(this);
	syncButton->setObjectName(QStringLiteral("SendSyncButton"));
	//: Latching key on the Send card: delays this device by the Send latency
	//: so both devices play in time.
	syncButton->setText(tr("Sync latency"));
	syncButton->setCheckable(true);
	syncButton->setToolTip(tr("Delays this device's own channels by the same latency, so both devices play in time"));
	connect(syncButton, &QToolButton::clicked, this, &SendCardEditor::syncClicked);
	fields->addWidget(syncButton, 1, 2, Qt::AlignLeft | Qt::AlignVCenter);

	// A phone gives each field the width under its caption: the mode under
	// the endpoint, the key under the latency.
	PhoneReflow::regrid(fields, { { toCaption, 0, 0 }, { targetCombo, 0, 1 }, { modeSegment, 1, 1 },
		{ latencyCaption, 2, 0 }, { latencyBlock, 2, 1 }, { syncButton, 3, 1 } });
	if (PhoneReflow::cards())
		fields->setColumnStretch(1, 1);
	layout->addLayout(fields);

	// The validation line Hilbert, Velvet and NewChannel use, which every
	// skin dresses.
	warning = makeCardValidationMessage(this);
	rowBody.validationMessage = warning;
	layout->addWidget(warning);

	// The routing is a section of its own under the fields. Folded, it is
	// one line that still says what is routed (RoutingSectionHead).
	// Named in the same register as the export module above it (an engraving
	// token or the translated caption, ISkin::fieldCaption).
	routingHead = new RoutingSectionHead(caption("CHANNEL MAPPING", tr("Channel mapping")),
		QStringLiteral("SendFieldCaption"), this);
	routingHead->hide();
	connect(routingHead, &RoutingSectionHead::foldChosen, this, [this](bool) {
		routingFoldChosen = true;
	});
	layout->addWidget(routingHead);

	routingLayout = new QVBoxLayout();
	routingLayout->setContentsMargins(0, 0, 0, 0);
	layout->addLayout(routingLayout);

	CommandRowInfo rowInfo;
	rowInfo.type = filterCardKindType(FilterCardKind::Send);
	rowInfo.command = QStringLiteral("send");
	SkinManager::instance()->prepareCommandRow(rowInfo, nullptr, nullptr, this);

	updating = true;
	{
		const QSignalBlocker blockMode(modeSegment);
		modeSegment->setCurrentIndex(model.mode() == SendCommand::Mode::Replace ? 1 : 0);
	}
	syncButton->setChecked(model.compensate());
	updating = false;
	showLatency();

	loadEndpoints();
	rebuildRoutingView();
	updateWarning();
}

void SendCardEditor::store(QString& command, QString& parameters)
{
	command = QStringLiteral("Send");
	parameters = model.serialize();
}

void SendCardEditor::setChannelFlow(const ChannelFlowAtLine& flow)
{
	const size_t count = std::min(flow.deviceChannelCount, flow.namesInScope.size());
	if (rowSources == flow.namesInScope && ownChannels.size() == count)
		return;
	rowSources = flow.namesInScope;
	ownChannels.assign(flow.namesInScope.begin(), flow.namesInScope.begin() + std::ptrdiff_t(count));
	loadEndpoints();
	rebuildRoutingView();
	updateWarning();
}

void SendCardEditor::setDeviceSampleRate(unsigned sampleRate)
{
	ownSampleRate = sampleRate;
	showLatency();
}

void SendCardEditor::loadPreferences(const QVariantMap& prefs)
{
	const QString key = QStringLiteral("routingFolded");
	if (!prefs.contains(key))
		return;
	routingFoldChosen = true;
	routingHead->setFolded(prefs.value(key).toBool());
}

void SendCardEditor::storePreferences(QVariantMap& prefs)
{
	if (routingFoldChosen)
		prefs.insert(QStringLiteral("routingFolded"), routingHead->isFolded());
}

double SendCardEditor::sampleRate() const
{
	return ownSampleRate != 0 ? double(ownSampleRate) : FallbackSampleRate;
}

double SendCardEditor::periodMs() const
{
	return ownPeriodMs > 0.0 ? ownPeriodMs : AssumedPeriodMs;
}

double SendCardEditor::defaultLatencyMs() const
{
	return 2.0 * periodMs();
}

double SendCardEditor::maximumLatencyMs() const
{
	const double reserveFrames = 2.0 * periodMs() * sampleRate() / 1000.0;
	const double frames = double(eapo::ipc::send::capacityFrames) - reserveFrames - 1.0;
	return std::max(KnobMinimumMs * 2.0, frames * 1000.0 / sampleRate());
}

double SendCardEditor::effectiveLatencyMs() const
{
	switch (model.latencyUnit())
	{
	case SendCommand::LatencyUnit::Milliseconds:
		return model.latency();
	case SendCommand::LatencyUnit::Samples:
		return model.latency() * 1000.0 / sampleRate();
	case SendCommand::LatencyUnit::Default:
		break;
	}
	return defaultLatencyMs();
}

void SendCardEditor::showLatency()
{
	const bool samples = model.latencyUnit() == SendCommand::LatencyUnit::Samples;
	const double ms = effectiveLatencyMs();
	const QString unit = samples ? tr("samples") : QStringLiteral("ms");
	const int decimals = samples ? 0 : 2;
	const double shown = samples ? std::round(ms * sampleRate() / 1000.0) : ms;

	const bool wasUpdating = updating;
	updating = true;
	{
		const QSignalBlocker blockKnob(latencyKnob);
		latencyKnob->setValue(knobFromMs(ms, maximumLatencyMs()));
	}
	// The number alone, as the Delay knob gives it; the value window says the
	// unit.
	latencyKnob->setValueText(number(shown, decimals));
	{
		const QSignalBlocker blockValue(latencyValue);
		latencyValue->setUnit(unit);
		latencyValue->setDecimals(decimals);
		latencyValue->setValue(shown);
	}
	// The default in the unit the value shows, written as plainly as it can
	// be: "20 ms", not "20.00 ms".
	const double defaultMs = defaultLatencyMs();
	const double defaultShown = samples ? std::round(defaultMs * sampleRate() / 1000.0) : defaultMs;
	const int defaultDecimals = samples || defaultShown == std::round(defaultShown) ? 0 : 2;
	//: The Send card's default latency, always shown under the value: "Default 20 ms".
	latencyDefault->setText(caption("DEFAULT", tr("Default")) + QLatin1Char(' ')
		+ number(defaultShown, defaultDecimals) + QLatin1Char(' ') + unit);
	updating = wasUpdating;
}

void SendCardEditor::loadEndpoints()
{
	std::vector<SendCardModel::Endpoint> endpoints;
	QString ownGuid;
	if (filterTable != nullptr)
	{
		const std::shared_ptr<AbstractAPOInfo> selected = filterTable->getSelectedDevice();
		if (selected != nullptr)
		{
			ownGuid = QString::fromStdWString(selected->getDeviceGuid());
			ownSampleRate = selected->getSampleRate();
		}
		if (ownGuid != ownEndpoint)
		{
			ownEndpoint = ownGuid;
			ownPeriodMs = 0.0;
		}
		requestPeriod();
		for (const std::shared_ptr<AbstractAPOInfo>& device : filterTable->getOutputDevices())
		{
			// ASIO and Voicemeeter entries are not endpoints of the audio
			// service; a Send line cannot reach them. The entry says what it
			// is; its display label is not asked (audit #566 TD-34).
			if (device == nullptr || device->kind() == AbstractAPOInfo::Kind::Asio
				|| device->kind() == AbstractAPOInfo::Kind::Voicemeeter)
				continue;
			SendCardModel::Endpoint endpoint;
			endpoint.guid = QString::fromStdWString(device->getDeviceGuid());
			endpoint.name = QStringLiteral("%1 (%2)").arg(QString::fromStdWString(device->getConnectionName()),
				QString::fromStdWString(device->getDeviceName()));
			endpoint.channels = ChannelLayout::getChannelNames(int(device->getChannelCount()),
				int(device->getChannelMask()));
			endpoint.receives = device->receivesFromEndpoints();
			endpoints.push_back(endpoint);
		}
	}
	model.setEndpoints(ownGuid, endpoints);

	updating = true;
	targetCombo->clear();
	for (const SendCardModel::Endpoint& endpoint : model.targets())
	{
		targetCombo->addItem(endpoint.name, endpoint.guid);
		if (!endpoint.channels.empty() && !endpoint.receives)
			targetCombo->setItemData(targetCombo->count() - 1,
				tr("The Send option of this endpoint is off in the Device Selector"), Qt::ToolTipRole);
	}
	targetCombo->setCurrentIndex(model.targetIndex());
	targetCombo->setPlaceholderText(tr("Choose an endpoint"));
	updating = false;
	showLatency();
}

void SendCardEditor::requestPeriod()
{
	if (ownEndpoint.isEmpty())
		return;
	const auto cached = periodCache().constFind(ownEndpoint);
	if (cached != periodCache().constEnd())
	{
		ownPeriodMs = cached.value();
		return;
	}
#ifdef Q_OS_WIN
	if (periodAsked == ownEndpoint)
		return;
	periodAsked = ownEndpoint;
	// COM and the audio service can stall on a slow device, so the question
	// goes to the probe thread (audit #422 TD-04), as the device format
	// badge's does.
	const std::wstring guid = ownEndpoint.toStdWString();
	BackgroundProbe::runFor(this, [guid]() { return AudioFormatProbe::probe(guid, false).defaultPeriodMs; },
		[this, endpoint = ownEndpoint](double period) {
			if (period <= 0.0)
				return;
			periodCache().insert(endpoint, period);
			if (endpoint != ownEndpoint)
				return;
			ownPeriodMs = period;
			showLatency();
		});
#endif
}

void SendCardEditor::targetChosen(int index)
{
	if (updating || index < 0)
		return;
	model.setTarget(targetCombo->itemData(index).toString());
	rebuildRoutingView();
	updateWarning();
	emit updateModel();
}

void SendCardEditor::modeChosen(int index)
{
	if (updating || index < 0)
		return;
	model.setMode(index == 1 ? SendCommand::Mode::Replace : SendCommand::Mode::Mix);
	emit updateModel();
}

void SendCardEditor::latencyTurned(int knobValue)
{
	if (updating)
		return;
	const double ms = msFromKnob(knobValue, maximumLatencyMs());
	// A turn keeps the unit the line writes. Milliseconds keep two decimals,
	// the value's precision; samples are whole.
	if (model.latencyUnit() == SendCommand::LatencyUnit::Samples)
		model.setLatency(SendCommand::LatencyUnit::Samples, std::max(1.0, std::round(ms * sampleRate() / 1000.0)));
	else
	{
		// Rounding to the written precision can carry the knob's top stop past
		// the ring: at 352.8 kHz the stop is 72.877 ms (25711 frames) and 72.88 ms
		// is 25712, which the engine refuses. A value past the stop takes the
		// stop rounded down instead.
		const double maximum = maximumLatencyMs();
		double rounded = std::round(ms * 100.0) / 100.0;
		if (rounded > maximum)
			rounded = std::floor(maximum * 100.0) / 100.0;
		model.setLatency(SendCommand::LatencyUnit::Milliseconds, rounded);
	}
	showLatency();
	emit updateModel();
}

void SendCardEditor::latencyTyped(double value)
{
	if (updating)
		return;
	const bool samples = model.latencyUnit() == SendCommand::LatencyUnit::Samples;
	const double ms = samples ? value * 1000.0 / sampleRate() : value;
	// The engine refuses a latency of zero or less and one the ring cannot
	// hold; the value returns to what the line says.
	if (!(value > 0.0) || ms > maximumLatencyMs() || (samples && value != std::floor(value)))
	{
		showLatency();
		return;
	}
	model.setLatency(samples ? SendCommand::LatencyUnit::Samples : SendCommand::LatencyUnit::Milliseconds, value);
	showLatency();
	emit updateModel();
}

void SendCardEditor::latencyReset()
{
	if (updating || model.latencyUnit() == SendCommand::LatencyUnit::Default)
		return;
	model.setLatency(SendCommand::LatencyUnit::Default, 0.0);
	showLatency();
	emit updateModel();
}

void SendCardEditor::syncClicked(bool on)
{
	if (updating)
		return;
	model.setCompensate(on);
	emit updateModel();
}

void SendCardEditor::routingEdited()
{
	if (routingView == nullptr)
		return;
	model.setAssignments(routingView->assignments());
	updateRoutingSummary();
	updateWarning();
	emit updateModel();
}

void SendCardEditor::updateRoutingSummary()
{
	// The routing as the line writes it; rows without a connection are not
	// part of the line and not part of the summary.
	routingHead->setSummary(CopyRoutingAdapter::serialize(model.assignments()));
}

void SendCardEditor::rebuildRoutingView()
{
	// The old view may be the signal sender that led here (routingEdited), so
	// it cannot be deleted synchronously.
	if (routingScroll != nullptr)
	{
		routingLayout->removeWidget(routingScroll);
		routingScroll->hide();
		routingView->hide();
		// The view is the scroll's child and goes with it.
		routingScroll->deleteLater();
		routingScroll = nullptr;
		routingView = nullptr;
	}

	IRoutingRenderer* renderer = SkinManager::instance()->routingRenderer();
	if (renderer == nullptr || model.target().isEmpty())
	{
		// No endpoint, no routing view: there is no section to fold.
		routingHead->setBody(nullptr);
		routingHead->hide();
		return;
	}

	// Targets: the receiving endpoint's channels, then any the line names
	// that the endpoint does not have (so they stay visible and removable).
	std::vector<std::wstring> targets = model.targetChannels();
	for (const Assignment& assignment : model.assignments())
		appendOnce(targets, assignment.targetChannel);

	// Sources: this line's channels, device and virtual, then any the line
	// names that are not in scope here (the engine rejects those; showing
	// them lets the user disconnect them).
	RoutingPortModel portModel;
	std::vector<std::wstring> sources = rowSources;
	for (const Assignment& assignment : model.assignments())
		for (const Assignment::Summand& summand : assignment.sourceSum)
			appendOnce(sources, summand.channel);
	for (const std::wstring& source : sources)
		portModel.fixedSources.append(QString::fromStdWString(source));
	// Virtual is judged against both devices' channels: this device's for
	// the sources, the receiver's for the targets.
	portModel.deviceChannels = ownChannels;
	for (const std::wstring& channel : model.targetChannels())
		appendOnce(portModel.deviceChannels, channel);

	routingView = renderer->create(model.assignments(), targets, portModel, this,
		SkinManager::instance()->tokens());
	// A board wider than the card (a Rack or Matrix grid over a line or a
	// receiving endpoint with many channels) scrolls sideways, as the
	// MultiConvolution card's does, instead of losing its last columns at the
	// card's edge (the maintainer's answer to audit #566, question 9).
	routingScroll = new RoutingViewScroll(routingView, this);
	if (PhoneReflow::cards())
	{
		// On a phone the board pans under the finger, and the bar under it is
		// a thin line that only shows there is more to the right.
		const QColor ink(SkinManager::instance()->tokens().text);
		routingScroll->horizontalScrollBar()->setStyleSheet(QStringLiteral(
			"QScrollBar:horizontal { height: 4px; background: rgba(%1, %2, %3, 0.10); border: none; margin: 0px; }"
			"QScrollBar::handle:horizontal { background: rgba(%1, %2, %3, 0.45); border: none; border-radius: 2px; min-width: 32px; }"
			"QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; border: none; background: none; }"
			"QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: transparent; }")
			.arg(ink.red()).arg(ink.green()).arg(ink.blue()));
		PhoneScroll::enable(routingScroll->viewport());
	}
	routingLayout->addWidget(routingScroll);
	connect(routingView, &RoutingView::routingChanged, this, &SendCardEditor::routingEdited);
	// The new view takes the section's fold state.
	routingHead->setBody(routingScroll);
	routingHead->show();
	updateRoutingSummary();
}

void SendCardEditor::updateWarning()
{
	const QString text = model.warning();
	// An endpoint id has no spaces; on a phone it may break after each
	// hyphen instead of running past the card's edge.
	warning->setText(PhoneReflow::cards() ? QString(text).replace(QLatin1Char('-'), QStringLiteral("-\u200B")) : text);
	warning->setVisible(!text.isEmpty());
}

#include "CardCreators.h"

IFilterGUI* CardEditors::createSend(FilterTable* filterTable, const QString&, const QString& parameters)
{
	// SendCommand owns the grammar. Text it rejects falls through to the raw
	// line editor rather than opening a card the first click would rewrite;
	// the picker's empty "Send:" opens an empty card, as MultiConvolution's
	// template does.
	SendCardModel probe;
	if (!probe.load(parameters))
		return nullptr;
	return new SendCardEditor(filterTable, parameters);
}
