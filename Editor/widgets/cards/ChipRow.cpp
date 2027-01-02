/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ChipRow.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>

#include "Editor/SkinManager.h"
#include "Editor/phone/PhoneReflow.h"
#include "Editor/skins/ISkin.h"

ChipRows::ChipRows(QWidget* owner, QGridLayout* grid, const QString& chipName, const QString& captionName)
	: owner(owner), grid(grid), chipName(chipName), captionName(captionName), phoneLayout(PhoneReflow::cards())
{
}

QToolButton* ChipRows::chip(const QString& label, const QString& tip) const
{
	QToolButton* chip = new QToolButton(owner);
	chip->setObjectName(chipName);
	chip->setText(label);
	chip->setCheckable(true);
	chip->setProperty("chipRow", true);
	if (!tip.isEmpty())
		chip->setToolTip(tip);
	return chip;
}

QHBoxLayout* ChipRows::row()
{
	QHBoxLayout* row = new QHBoxLayout();
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(6);
	return row;
}

QLabel* ChipRows::caption(const FieldCaptionText& name) const
{
	return caption(SkinManager::instance()->fieldCaption(name));
}

QLabel* ChipRows::caption(const QString& text) const
{
	QLabel* caption = new QLabel(text, owner);
	caption->setObjectName(captionName);
	caption->setProperty("cardRole", QStringLiteral("fieldCaption"));
	return caption;
}

void ChipRows::addRow(QLabel* caption, QHBoxLayout* row, int span)
{
	row->addStretch(1);
	if (phoneLayout)
		grid->addWidget(caption, gridRow++, 0, Qt::AlignLeft | Qt::AlignVCenter);
	else
		grid->addWidget(caption, gridRow, 0, Qt::AlignRight | Qt::AlignVCenter);
	if (QWidget* wrapped = PhoneReflow::wrap(row, owner, 6, 6))
		grid->addWidget(wrapped, gridRow++, 0);
	else
		grid->addLayout(row, gridRow++, phoneLayout ? 0 : 1, 1, phoneLayout ? 1 : span);
}

void ChipRows::addRow(const FieldCaptionText& name, QHBoxLayout* row, int span)
{
	addRow(caption(name), row, span);
}
