/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneReflow.h"

#include <QBoxLayout>
#include <QGridLayout>
#include <QWidget>

#include "Editor/SkinManager.h"
#include "Editor/widgets/FlowLayout.h"
#include "PhoneLayout.h"

namespace
{
// Takes every item out of layout; widgets are returned in order, nested
// layouts each get a plain host widget, spacers are deleted.
QList<QWidget*> takeWidgets(QLayout* layout, QWidget* parent)
{
	QList<QWidget*> widgets;
	while (QLayoutItem* item = layout->takeAt(0))
	{
		if (QWidget* widget = item->widget())
			widgets.append(widget);
		else if (QLayout* nested = item->layout())
		{
			auto* host = new QWidget(parent);
			host->setObjectName(QStringLiteral("PhoneWrapGroup"));
			host->setStyleSheet(QStringLiteral("#PhoneWrapGroup { background: transparent; }"));
			nested->setParent(nullptr);
			// The item is the nested layout itself; it now belongs to host.
			host->setLayout(nested);
			widgets.append(host);
			continue;
		}
		delete item;
	}
	return widgets;
}
}

namespace PhoneReflow
{
bool cards()
{
	return PhoneLayout::active() && !SkinManager::instance()->isHeritage();
}

QWidget* wrap(QBoxLayout* row, QWidget* parent, int horizontalSpacing, int verticalSpacing)
{
	if (!cards() || row == nullptr)
		return nullptr;
	auto* host = new QWidget(parent);
	// The skins paint every plain QWidget with the window background; this
	// one only holds the row's parts and shows the card under them.
	host->setObjectName(QStringLiteral("PhoneWrapRow"));
	host->setStyleSheet(QStringLiteral("#PhoneWrapRow { background: transparent; }"));
	auto* flow = new FlowLayout(host, 0, horizontalSpacing, verticalSpacing);
	flow->setLinesCentred(true);
	for (QWidget* widget : takeWidgets(row, host))
	{
		widget->setParent(host);
		flow->addWidget(widget);
	}
	delete row;
	return host;
}

void wrapInPlace(QWidget* host, int horizontalSpacing, int verticalSpacing)
{
	if (!cards() || host == nullptr || host->layout() == nullptr)
		return;
	QLayout* old = host->layout();
	const QList<QWidget*> widgets = takeWidgets(old, host);
	delete old;
	auto* flow = new FlowLayout(host, 0, horizontalSpacing, verticalSpacing);
	flow->setLinesCentred(true);
	for (QWidget* widget : widgets)
		flow->addWidget(widget);
}

void regridInPlace(QWidget* host, const QList<Cell>& cells)
{
	if (!cards() || host == nullptr || host->layout() == nullptr)
		return;
	QLayout* old = host->layout();
	const QMargins margins = old->contentsMargins();
	const int spacing = old->spacing();
	takeWidgets(old, host);
	delete old;
	auto* grid = new QGridLayout(host);
	grid->setContentsMargins(margins);
	grid->setHorizontalSpacing(spacing);
	grid->setVerticalSpacing(spacing);
	for (const Cell& cell : cells)
	{
		if (cell.widget != nullptr)
			grid->addWidget(cell.widget, cell.row, cell.column, cell.rowSpan, cell.columnSpan);
	}
	grid->setColumnStretch(2, 1);
}

void regrid(QGridLayout* grid, const QList<Cell>& cells)
{
	if (!cards() || grid == nullptr)
		return;
	while (QLayoutItem* item = grid->takeAt(0))
		delete item;
	for (int column = 0; column < grid->columnCount(); ++column)
		grid->setColumnStretch(column, 0);
	for (const Cell& cell : cells)
	{
		if (cell.widget != nullptr)
			grid->addWidget(cell.widget, cell.row, cell.column, cell.rowSpan, cell.columnSpan);
	}
}
}
