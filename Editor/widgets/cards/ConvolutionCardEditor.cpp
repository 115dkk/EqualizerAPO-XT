/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ConvolutionCardEditor.h"

#include <QHBoxLayout>

#include "Editor/FilterTable.h"
#include "Editor/SkinManager.h"
#include "Editor/skins/ISkin.h"
#include "FileReferenceController.h"
#include "filters/ConvolutionCommand.h"

ConvolutionCardEditor::ConvolutionCardEditor(FilterTable* filterTable, const QString& path, QWidget* parent)
	: IFilterGUI(parent)
{
	setObjectName(QStringLiteral("ConvolutionCardEditor"));
	setProperty("cardRole", QStringLiteral("root"));
	setAttribute(Qt::WA_StyledBackground, true);
	buildConvolutionReadout(impulse, this, filterTable, ReferenceCardKind::Convolution, path,
		[this]() { updateConvolutionReadout(impulse); });
	rowBody.reference = impulse.view;

	QHBoxLayout* layout = new QHBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->addWidget(impulse.view);

	// Let the active skin decorate this convolution body (the row is recreated on
	// skin switches, so construction is the only moment needed).
	CommandRowInfo rowInfo;
	rowInfo.type = filterCardKindType(FilterCardKind::Convolution);
	rowInfo.command = QStringLiteral("convolution");
	SkinManager::instance()->prepareCommandRow(rowInfo, nullptr, nullptr, this);

	updateConvolutionReadout(impulse);
}

void ConvolutionCardEditor::store(QString& command, QString& parameters)
{
	command = QStringLiteral("Convolution");

	ConvolutionCommand cmd;
	cmd.path = impulse.reference->writtenPath().toStdWString();
	parameters = QString::fromStdWString(cmd.serialize());
}

void ConvolutionCardEditor::setDeviceSampleRate(unsigned)
{
	// The readout asks the table for the rate.
	updateConvolutionReadout(impulse);
}

#include "CardCreators.h"
#include "filters/ConvolutionCommand.h"

IFilterGUI* CardEditors::createConvolution(FilterTable* filterTable, const QString& command, const QString& parameters)
{
	// ConvolutionCommand owns the line grammar; the path it yields preserves
	// the author's quotes/variables so store() round-trips the config text. A
	// key the parser rejects (only "Convolution" exactly runs, unlike the
	// numbered Filter form) must fall through instead of opening a card with an
	// empty path, which the first interaction would write back over the line.
	ConvolutionCommand cmd;
	if (!ConvolutionCommand::parse(command.trimmed().toStdWString(), parameters.toStdWString(), cmd))
		return nullptr;
	return new ConvolutionCardEditor(filterTable, QString::fromStdWString(cmd.path));
}
