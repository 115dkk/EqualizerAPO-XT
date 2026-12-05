/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "DitherFilterGUI.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QGridLayout>
#include <QLabel>
#include <QStandardItemModel>

namespace
{
	// The card's texts in the card's context (Editor/widgets/cards/
	// DitherCardEditor.cpp), so the catalogues translate this row too.
	const char* const cardContext = "DitherCardEditor";

	struct AlgorithmChoice
	{
		DitherAlgorithm algorithm = DitherAlgorithm::Tpdf;
		const char* label = nullptr;
		const char* tip = nullptr;
	};

	// TPDF, NJAD and Naturalize are the names the line itself writes, so they
	// stay as they are in every language, as on the card.
	const AlgorithmChoice algorithmChoices[] = {
		{ DitherAlgorithm::Tpdf, "TPDF",
			QT_TRANSLATE_NOOP("DitherCardEditor", "Triangular dither, the textbook method. It turns quantization distortion into a steady noise floor.") },
		{ DitherAlgorithm::Njad, "NJAD",
			QT_TRANSLATE_NOOP("DitherCardEditor", "Airwindows NotJustAnotherDither. No random noise: it pushes the rounding error toward high "
				"frequencies by feeding it back. Low-level harmonics stay partly audible.") },
		{ DitherAlgorithm::Naturalize, "Naturalize",
			QT_TRANSLATE_NOOP("DitherCardEditor", "Airwindows NaturalizeDither. It rounds with a small random offset. Airwindows ships it at "
				"24 bits only; other depths here use the same method at that depth.") },
	};

	QString cardText(const char* text)
	{
		return QCoreApplication::translate(cardContext, text);
	}
}

DitherFilterGUI::DitherFilterGUI(const QString& parameters)
	: originalParameters(parameters.trimmed())
{
	model.load(parameters);

	QGridLayout* grid = new QGridLayout(this);
	grid->setContentsMargins(0, 0, 0, 0);
	grid->setHorizontalSpacing(6);
	grid->setVerticalSpacing(2);

	grid->addWidget(new QLabel(QCoreApplication::translate("FilterCardModel", "Dither"), this), 0, 0);

	// No Off choice, as on the card: the row's switch turns the line off. An
	// Off line (written outside the Editor) shows the line's own word as an
	// entry that cannot be picked, gone once another algorithm is.
	algorithmBox = new QComboBox(this);
	algorithmBox->setObjectName(QStringLiteral("DitherAlgorithmList"));
	if (model.hasAlgorithm() && model.algorithm() == DitherAlgorithm::Off)
	{
		algorithmBox->addItem(QStringLiteral("Off"), static_cast<int>(DitherAlgorithm::Off));
		if (const QStandardItemModel* items = qobject_cast<const QStandardItemModel*>(algorithmBox->model()))
			items->item(0)->setEnabled(false);
	}
	for (const AlgorithmChoice& choice : algorithmChoices)
	{
		algorithmBox->addItem(QString::fromLatin1(choice.label), static_cast<int>(choice.algorithm));
		algorithmBox->setItemData(algorithmBox->count() - 1, cardText(choice.tip), Qt::ToolTipRole);
	}
	algorithmBox->setCurrentIndex(model.hasAlgorithm() ? algorithmBox->findData(static_cast<int>(model.algorithm())) : -1);
	algorithmBox->setToolTip(algorithmBox->currentData(Qt::ToolTipRole).toString());
	grid->addWidget(algorithmBox, 0, 1);

	depthBox = new QComboBox(this);
	depthBox->setObjectName(QStringLiteral("DitherDepthList"));
	fillDepths();
	grid->addWidget(depthBox, 0, 2);
	// The lists stay at the left; the rest of the width stays empty.
	grid->setColumnStretch(3, 1);

	validation = new QLabel(model.error(), this);
	validation->setWordWrap(true);
	validation->setVisible(!model.error().isEmpty());
	grid->addWidget(validation, 1, 1, 1, 3);

	// activated, not currentIndexChanged: only a pick writes the line, never
	// the selection set while loading or refilling.
	connect(algorithmBox, &QComboBox::activated, this, &DitherFilterGUI::algorithmActivated);
	connect(depthBox, &QComboBox::activated, this, &DitherFilterGUI::depthActivated);
}

void DitherFilterGUI::store(QString& command, QString& parameters)
{
	command = QStringLiteral("Dither");
	parameters = picked ? model.serialize() : originalParameters;
}

void DitherFilterGUI::algorithmActivated(int index)
{
	const DitherAlgorithm algorithm = static_cast<DitherAlgorithm>(algorithmBox->itemData(index).toInt());
	// Picking the algorithm already written changes nothing, unless the line
	// is one the engine refuses: then it writes the line the lists show.
	if (model.error().isEmpty() && model.hasAlgorithm() && algorithm == model.algorithm())
		return;
	model.setAlgorithm(algorithm);
	const int off = algorithmBox->findData(static_cast<int>(DitherAlgorithm::Off));
	if (off >= 0)
	{
		const bool blocked = algorithmBox->blockSignals(true);
		algorithmBox->removeItem(off);
		algorithmBox->setCurrentIndex(algorithmBox->findData(static_cast<int>(algorithm)));
		algorithmBox->blockSignals(blocked);
	}
	algorithmBox->setToolTip(algorithmBox->currentData(Qt::ToolTipRole).toString());
	// A depth the line did not say is now auto, and an Off line's depth
	// applies again.
	fillDepths();
	commit();
}

void DitherFilterGUI::depthActivated(int index)
{
	const unsigned depth = depthBox->itemData(index).toUInt();
	if (!model.depthApplies()
		|| (model.error().isEmpty() && model.hasDepth() && depth == model.depth()))
		return;
	model.setDepth(depth);
	// A written depth outside Auto/16/24 leaves the list once another is picked.
	fillDepths();
	commit();
}

void DitherFilterGUI::fillDepths()
{
	const bool blocked = depthBox->blockSignals(true);
	depthBox->clear();
	for (unsigned depth : model.depthChoices())
	{
		if (depth == 0)
		{
			depthBox->addItem(cardText(QT_TRANSLATE_NOOP("DitherCardEditor", "Auto")), depth);
			depthBox->setItemData(depthBox->count() - 1,
				cardText(QT_TRANSLATE_NOOP("DitherCardEditor", "Follows the depth the device receives; does nothing when the device takes float samples")),
				Qt::ToolTipRole);
		}
		else
		{
			depthBox->addItem(cardText(QT_TRANSLATE_NOOP("DitherCardEditor", "%1 bit")).arg(depth), depth);
		}
	}
	depthBox->setCurrentIndex(model.hasDepth() ? depthBox->findData(model.depth()) : -1);
	depthBox->setEnabled(model.depthApplies());
	depthBox->blockSignals(blocked);
}

void DitherFilterGUI::commit()
{
	// Every pick writes a canonical line, so the engine's message is gone.
	picked = true;
	validation->setText(model.error());
	validation->setVisible(!model.error().isEmpty());
	emit updateModel();
}
