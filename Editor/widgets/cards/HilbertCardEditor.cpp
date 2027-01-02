/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/phone/PhoneLayout.h"
#include "Editor/phone/PhoneStyle.h"
#include "Editor/phone/PhoneReflow.h"
#include "HilbertCardEditor.h"
#include "CardValidationMessage.h"

#include <algorithm>
#include <functional>

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

#include "Editor/FilterTable.h"
#include "Editor/widgets/FlowLayout.h"
#include "Editor/widgets/SegmentedControl.h"
#include "Editor/widgets/cards/ChannelSelectionModel.h"
#include "Editor/widgets/cards/CardCreators.h"
#include "devices/AbstractAPOInfo.h"
#include "audio/ChannelLayout.h"
#include "filters/ChannelCommand.h"
#include "filters/HilbertFilter.h"

namespace
{
unsigned readoutSampleRate(unsigned deviceRate)
{
	return deviceRate == 0 ? 48000 : deviceRate;
}

std::vector<std::wstring> tableDeviceChannels(FilterTable* table)
{
	const std::shared_ptr<AbstractAPOInfo> device =
		table == nullptr ? nullptr : table->getSelectedDevice();
	if (device == nullptr)
		return {};
	return ChannelLayout::getChannelNames(device->getChannelCount(),
		device->getChannelMask());
}

std::vector<std::wstring> parseSelection(const QString& text)
{
	ChannelCommand command;
	ChannelCommand::parse(L"Channel", text.toStdWString(), command);
	return command.channels;
}

QString selectionText(const std::vector<std::wstring>& channels)
{
	QStringList result;
	for (const std::wstring& channel : channels)
		result.append(QString::fromStdWString(channel));
	return result.join(QLatin1Char(' '));
}

QWidget* readoutBlock(QWidget* parent, const QString& caption, QLabel*& value)
{
	QWidget* block = new QWidget(parent);
	block->setObjectName(QStringLiteral("HilbertReadoutBlock"));
	block->setProperty("cardRole", QStringLiteral("block"));
	QVBoxLayout* layout = new QVBoxLayout(block);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(4);
	QLabel* label = new QLabel(caption, block);
	label->setObjectName(QStringLiteral("HilbertCaption"));
	label->setProperty("cardRole", QStringLiteral("plainCaption"));
	label->setAlignment(Qt::AlignCenter);
	layout->addWidget(label);
	value = new QLabel(block);
	value->setObjectName(QStringLiteral("HilbertReadout"));
	value->setAlignment(Qt::AlignCenter);
	layout->addWidget(value);
	block->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
	return block;
}
}

// Two instances provide the Shift and Align roles. It deliberately reuses the
// Channel card's model and chip object names, so aliases, device order and all
// five skins stay one vocabulary instead of a second channel picker.
class ChannelRoleSelector final : public QWidget
{
public:
	ChannelRoleSelector(const QString& caption, const QString& initial,
		bool allowAll, QWidget* parent)
		: QWidget(parent), text(initial), allowAll(allowAll)
	{
		setObjectName(QStringLiteral("HilbertChannelRole"));
		setProperty("cardRole", QStringLiteral("block"));
		QVBoxLayout* root = new QVBoxLayout(this);
		root->setContentsMargins(0, 0, 0, 0);
		root->setSpacing(6);
		QLabel* label = new QLabel(caption, this);
		label->setObjectName(QStringLiteral("HilbertCaption"));
		label->setProperty("cardRole", QStringLiteral("plainCaption"));
		root->addWidget(label);
		container = new QWidget(this);
		container->setObjectName(QStringLiteral("HilbertChannelChips"));
		container->setProperty("cardRole", QStringLiteral("block"));
		flow = new FlowLayout(container, 0, 6, 6);
		root->addWidget(container);
		model.load(text, deviceChannels);
		rebuild();
	}

	void configure(const std::vector<std::wstring>& channels)
	{
		deviceChannels = channels;
		model.load(text, deviceChannels);
		rebuild();
	}

	std::vector<std::wstring> selection() const
	{
		return parseSelection(model.serialize());
	}

	std::function<void()> onChanged;

private:
	void commit()
	{
		text = model.serialize();
		if (onChanged)
			onChanged();
	}

	void rebuild()
	{
		while (QLayoutItem* item = flow->takeAt(0))
		{
			// Later, not now: the add field's Enter runs this rebuild, and the
			// field is one of these widgets. QLineEdit keeps using itself after
			// its returnPressed handlers return, so deleting it here crashed
			// the Editor on every channel added that way.
			if (QWidget* widget = item->widget())
			{
				widget->hide();
				widget->deleteLater();
			}
			delete item;
		}
		const bool all = allowAll && model.allSelected();
		if (allowAll)
		{
			QToolButton* button = new QToolButton(container);
			button->setObjectName(QStringLiteral("ChannelChip"));
			button->setProperty("allChannels", true);
			button->setText(QStringLiteral("ALL"));
			button->setCheckable(true);
			button->setMinimumHeight(40);
			button->setChecked(all);
			connect(button, &QToolButton::toggled, this, [this](bool checked) {
				if (updating)
					return;
				model.setAllSelected(checked);
				for (int i = 0; i < flow->count(); ++i)
				{
					QWidget* widget = flow->itemAt(i)->widget();
					if (widget != nullptr
						&& !widget->property("allChannels").toBool())
						widget->setEnabled(!checked);
				}
				commit();
			});
			PhoneStyle::holdChip(button);
			flow->addWidget(button);
		}
		for (const ChannelChip& chip : model.chips())
		{
			QToolButton* button = new QToolButton(container);
			button->setObjectName(QStringLiteral("ChannelChip"));
			button->setText(chip.name);
			button->setCheckable(true);
			button->setMinimumHeight(40);
			button->setChecked(chip.selected);
			button->setProperty("customChannel", !chip.fromDevice);
			button->setEnabled(!all);
			const QString name = chip.name;
			connect(button, &QToolButton::toggled, this, [this, name, button](bool) {
				if (updating)
					return;
				model.toggle(name);
				if (allowAll && model.serialize().trimmed().isEmpty())
				{
					model.toggle(name);
					const QSignalBlocker blocker(button);
					button->setChecked(true);
					return;
				}
				commit();
			});
			PhoneStyle::holdChip(button);
			flow->addWidget(button);
		}
		QLineEdit* add = new QLineEdit(container);
		add->setObjectName(QStringLiteral("ChannelChipAdd"));
		add->setPlaceholderText(tr("Add channel"));
		add->setMaximumWidth(124);
		add->setMinimumHeight(40);
		if (PhoneLayout::active())
			PhoneStyle::holdControlHeight(add);
		add->setEnabled(!all);
		connect(add, &QLineEdit::returnPressed, this, [this, add]() {
			if (!model.addCustom(add->text()))
				return;
			text = model.serialize();
			rebuild();
			if (onChanged)
				onChanged();
		});
		flow->addWidget(add);
	}

	ChannelSelectionModel model;
	QString text;
	bool allowAll = false;
	bool updating = false;
	std::vector<std::wstring> deviceChannels;
	QWidget* container = nullptr;
	FlowLayout* flow = nullptr;
};

HilbertCardEditor::HilbertCardEditor(const HilbertCommand& command,
	unsigned sampleRate, const std::vector<std::wstring>& deviceChannels,
	const QString& validationError, QWidget* parent)
	: IFilterGUI(parent), current(command), sampleRate(sampleRate == 0 ? 48000 : sampleRate),
	  deviceChannels(deviceChannels)
{
	setObjectName(QStringLiteral("HilbertCardEditor"));
	setProperty("cardRole", QStringLiteral("root"));
	setAttribute(Qt::WA_StyledBackground, true);
	setToolTip(tr("A fixed 1025-tap linear-phase Hilbert FIR. Shifted channels receive the selected ±90° transform; aligned channels receive only its 512-sample group delay."));

	QVBoxLayout* root = new QVBoxLayout(this);
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(10);

	validation = makeCardValidationMessage(this, validationError);
	rowBody.validationMessage = validation;
	root->addWidget(validation);

	QHBoxLayout* modeRow = new QHBoxLayout();
	modeRow->setContentsMargins(0, 0, 0, 0);
	modeRow->setSpacing(18);
	QWidget* directionBlock = new QWidget(this);
	directionBlock->setObjectName(QStringLiteral("HilbertModeBlock"));
	directionBlock->setProperty("cardRole", QStringLiteral("block"));
	QVBoxLayout* directionLayout = new QVBoxLayout(directionBlock);
	directionLayout->setContentsMargins(0, 0, 0, 0);
	directionLayout->setSpacing(6);
	QLabel* directionCaption = new QLabel(tr("Direction"), directionBlock);
	directionCaption->setObjectName(QStringLiteral("HilbertCaption"));
	directionCaption->setProperty("cardRole", QStringLiteral("plainCaption"));
	directionCaption->setAlignment(Qt::AlignCenter);
	directionLayout->addWidget(directionCaption);
	direction = new SegmentedControl(directionBlock);
	direction->setObjectName(QStringLiteral("HilbertDirection"));
	direction->setLabels({QStringLiteral("−90°"), QStringLiteral("+90°")});
	direction->setRisingScale(true);
	direction->setMinimumHeight(40);
	direction->setCurrentIndex(current.directionDegrees < 0 ? 0 : 1);
	connect(direction, &SegmentedControl::currentIndexChanged, this, [this](int index) {
		current.directionDegrees = index == 0 ? -90 : 90;
		changed();
		refreshReadouts();
	});
	directionLayout->addWidget(direction);
	modeRow->addWidget(directionBlock);

	// The readouts share a row with the switches to leave room for the channel selectors.
	modeRow->addSpacing(6);
	modeRow->addWidget(readoutBlock(this, tr("Phase"), phaseValue));
	modeRow->addWidget(readoutBlock(this, tr("Latency"), latencyValue));
	QLabel* taps = nullptr;
	modeRow->addWidget(readoutBlock(this, tr("FIR"), taps));
	taps->setText(tr("%1 taps").arg(HilbertTapCount));
	QLabel* magnitude = nullptr;
	modeRow->addWidget(readoutBlock(this, tr("Passband"), magnitude));
	magnitude->setText(QStringLiteral("0.0 dB"));
	modeRow->addStretch(1);
	if (QWidget* wrapped = PhoneReflow::wrap(modeRow, this, 18, 10))
		root->addWidget(wrapped);
	else
		root->addLayout(modeRow);

	shiftedSelector = new ChannelRoleSelector(tr("Phase-shifted channels"),
		selectionText(current.shiftedChannels), true, this);
	alignedSelector = new ChannelRoleSelector(tr("Latency-aligned channels"),
		selectionText(current.alignedChannels), false, this);
	shiftedSelector->onChanged = [this] { changed(); };
	alignedSelector->onChanged = [this] { changed(); };
	for (const std::vector<std::wstring>* role :
		{&current.shiftedChannels, &current.alignedChannels})
		for (const std::wstring& channel : *role)
			if (channel != L"ALL"
				&& std::find(this->deviceChannels.begin(),
					this->deviceChannels.end(), channel)
					== this->deviceChannels.end())
				this->deviceChannels.push_back(channel);
	shiftedSelector->configure(deviceChannels);
	alignedSelector->configure(deviceChannels);
	root->addWidget(shiftedSelector);
	root->addWidget(alignedSelector);
	refreshReadouts();
}

void HilbertCardEditor::store(QString& command, QString& parameters)
{
	current.shiftedChannels = shiftedSelector->selection();
	current.alignedChannels = alignedSelector->selection();
	current.directionDegrees = direction->currentIndex() == 0 ? -90 : 90;
	command = QStringLiteral("Hilbert");
	parameters = QString::fromStdWString(current.serialize());
}

void HilbertCardEditor::setChannelFlow(const ChannelFlowAtLine& flow)
{
	// The first flow always builds the chips: only then does the card stand in
	// the list, whose sheet decides their size. After that they stay, and with
	// them the keyboard focus, while the names in scope are the same.
	if (namesInScope == flow.namesInScope)
		return;
	namesInScope = flow.namesInScope;
	for (const std::wstring& channel : flow.namesInScope)
		if (std::find(deviceChannels.begin(), deviceChannels.end(), channel)
			== deviceChannels.end())
			deviceChannels.push_back(channel);
	shiftedSelector->configure(deviceChannels);
	alignedSelector->configure(deviceChannels);
}

void HilbertCardEditor::setDeviceSampleRate(unsigned deviceRate)
{
	sampleRate = readoutSampleRate(deviceRate);
	refreshReadouts();
}

void HilbertCardEditor::changed()
{
	HilbertCommand candidate = current;
	candidate.shiftedChannels = shiftedSelector->selection();
	candidate.alignedChannels = alignedSelector->selection();
	HilbertCommand parsed;
	std::wstring error;
	if (!HilbertCommand::parse(L"Hilbert", candidate.serialize(), parsed, &error))
	{
		validation->setText(QString::fromStdWString(error));
		validation->setVisible(true);
		return;
	}
	current = candidate;
	validation->setVisible(false);
	emit updateModel();
}

void HilbertCardEditor::refreshReadouts()
{
	phaseValue->setText(current.directionDegrees < 0
		? QStringLiteral("−90°") : QStringLiteral("+90°"));
	const double milliseconds = 1000.0 * HilbertLatencySamples / sampleRate;
	latencyValue->setText(tr("%1 ms · %2 samples")
		.arg(milliseconds, 0, 'f', 2).arg(HilbertLatencySamples));
}

IFilterGUI* CardEditors::createHilbert(FilterTable* table, const QString& command, const QString& parameters)
{
	HilbertCommand parsed;
	std::wstring error;
	const bool valid = HilbertCommand::parse(command.toStdWString(),
		parameters.toStdWString(), parsed, &error);
	if (command != QStringLiteral("Hilbert"))
		return nullptr;
	return new HilbertCardEditor(parsed, readoutSampleRate(table == nullptr ? 0 : table->deviceSampleRate()),
		tableDeviceChannels(table),
		valid ? QString() : QString::fromStdWString(error));
}
