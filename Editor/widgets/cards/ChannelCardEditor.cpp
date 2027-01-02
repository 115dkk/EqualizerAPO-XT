/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/widgets/FlowLayout.h"
#include "Editor/phone/PhoneReflow.h"
#include "Editor/phone/PhoneStyle.h"
#include "ChannelCardEditor.h"

#include <QAbstractButton>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QToolButton>

#include "filters/ChannelCommand.h"

ChannelCardEditor::ChannelCardEditor(const QString& parameters, QWidget* parent)
	: IFilterGUI(parent), parameters(parameters)
{
	setObjectName(QStringLiteral("ChannelCardEditor"));
	setProperty("cardRole", QStringLiteral("root"));
	setAttribute(Qt::WA_StyledBackground, true);

	// A phone keeps ALL beside a run of chips that wraps, and puts the add
	// field on its own line, so neither the chips nor the field's text are
	// cut at the card's edge.
	const bool phone = PhoneReflow::cards();
	QVBoxLayout* phoneColumn = phone ? new QVBoxLayout(this) : nullptr;
	QHBoxLayout* layout = phone ? new QHBoxLayout() : new QHBoxLayout(this);
	if (phoneColumn != nullptr)
	{
		phoneColumn->setContentsMargins(0, 0, 0, 0);
		phoneColumn->setSpacing(6);
		phoneColumn->addLayout(layout);
	}
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(6);

	allChip = new QToolButton(this);
	allChip->setObjectName(QStringLiteral("ChannelChip"));
	allChip->setText(QStringLiteral("ALL"));
	allChip->setCheckable(true);
	allChip->setToolTip(tr("Select every channel"));
	// Stable QSS handle for the master chip, parallel to the Device card's
	// "allDevices" property; skins style ALL differently from a single seat.
	allChip->setProperty("allChannels", true);
	connect(allChip, &QToolButton::toggled, this, &ChannelCardEditor::allToggled);
	layout->addWidget(allChip, 0, phone ? Qt::AlignTop : Qt::Alignment());

	if (phone)
		chipLayout = new FlowLayout(0, 6, 6);
	else
		chipLayout = new QHBoxLayout();
	chipLayout->setContentsMargins(0, 0, 0, 0);
	chipLayout->setSpacing(6);
	layout->addLayout(chipLayout, phone ? 1 : 0);

	customEdit = new QLineEdit(this);
	rowBody.channelEditor = this;
	rowBody.allChannels = allChip;
	rowBody.channelChips = chipLayout;
	rowBody.addChannel = customEdit;
	customEdit->setObjectName(QStringLiteral("ChannelChipAdd"));
	customEdit->setPlaceholderText(tr("Add channel"));
	customEdit->setToolTip(tr("Add a custom or virtual channel name (e.g. VSL)"));
	customEdit->setMaximumWidth(124);
	connect(customEdit, &QLineEdit::returnPressed, this, &ChannelCardEditor::customEntered);
	if (phoneColumn != nullptr)
		phoneColumn->addWidget(customEdit, 0, Qt::AlignLeft);
	else
	{
		layout->addWidget(customEdit);
		layout->addStretch(1);
	}

	model.load(parameters, deviceChannels);
	reloadChips();
}

void ChannelCardEditor::store(QString& command, QString& storedParameters)
{
	command = QStringLiteral("Channel");
	storedParameters = model.serialize();
}

void ChannelCardEditor::setChannelFlow(const ChannelFlowAtLine& flow)
{
	// Re-seed the chips with the names in scope at this line (the device's
	// channels plus what Copy created above), keeping the current selection
	// (parameters tracks the latest edit). The selection this line hands the
	// rows below is computed from the stored line (computeChannelFlow).
	if (deviceChannels == flow.namesInScope)
		return;
	deviceChannels = flow.namesInScope;
	model.load(parameters, deviceChannels);
	reloadChips();
}

void ChannelCardEditor::allToggled(bool checked)
{
	if (updating)
		return;

	model.setAllSelected(checked);
	// ALL wins over individual selections when written, like the legacy
	// dialog; the chips stay live so the next pick narrows from ALL to that
	// seat (ChannelSelectionModel::toggle). Chips only re-sync here - a
	// rebuild inside a chip's own toggled signal would delete the emitting
	// button.
	syncChipStates();
	commitSelection();
}

void ChannelCardEditor::syncChipStates()
{
	updating = true;
	const bool all = model.allSelected();
	allChip->setChecked(all);
	const QList<ChannelChip>& chips = model.chips();
	for (int i = 0; i < chipLayout->count() && i < chips.size(); i++)
	{
		QAbstractButton* button = qobject_cast<QAbstractButton*>(chipLayout->itemAt(i)->widget());
		if (button != nullptr)
			// While ALL is written no single seat is: the chips read as the
			// line does.
			button->setChecked(chips[i].selected && !all);
	}
	updating = false;
}

void ChannelCardEditor::customEntered()
{
	if (!model.addCustom(customEdit->text()))
		return;

	customEdit->clear();
	// Safe to rebuild: the sender is the line edit, not one of the chips.
	reloadChips();
	commitSelection();
}

void ChannelCardEditor::reloadChips()
{
	updating = true;

	while (QLayoutItem* child = chipLayout->takeAt(0))
	{
		delete child->widget();
		delete child;
	}

	const bool all = model.allSelected();
	allChip->setChecked(all);

	for (const ChannelChip& chip : model.chips())
	{
		QToolButton* button = new QToolButton(this);
		button->setObjectName(QStringLiteral("ChannelChip"));
		button->setText(chip.name);
		button->setCheckable(true);
		// Custom/virtual channels are stylable separately (the channel badges
		// use a dashed outline for them; skins may do the same here).
		button->setProperty("customChannel", !chip.fromDevice);
		button->setChecked(chip.selected && !all);
		PhoneStyle::holdChip(button);
		const QString name = chip.name;
		connect(button, &QToolButton::toggled, this, [this, name](bool) {
			if (updating)
				return;
			const bool narrowed = model.allSelected();
			model.toggle(name);
			// Narrowing from ALL changed more than this chip: ALL released
			// and the other seats cleared.
			if (narrowed)
				syncChipStates();
			commitSelection();
		});
		chipLayout->addWidget(button);
	}

	updating = false;
}

void ChannelCardEditor::commitSelection()
{
	parameters = model.serialize();
	emit updateModel();
}

#include "CardCreators.h"

IFilterGUI* CardEditors::createChannel(FilterTable*, const QString&, const QString& parameters)
{
	return new ChannelCardEditor(parameters);
}
