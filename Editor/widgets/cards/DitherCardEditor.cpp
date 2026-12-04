/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/phone/PhoneReflow.h"
#include "DitherCardEditor.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

DitherCardEditor::DitherCardEditor(const QString& parameters, QWidget* parent)
	: IFilterGUI(parent)
{
	setObjectName(QStringLiteral("DitherCardEditor"));
	setAttribute(Qt::WA_StyledBackground, true);

	model.load(parameters);

	// Every choice is a chip in the Stage card's grammar: the skins dress
	// DitherChip in the same selector groups as StageChip.
	auto makeChip = [this](const QString& label, const QString& tip) {
		QToolButton* chip = new QToolButton(this);
		chip->setObjectName(QStringLiteral("DitherChip"));
		chip->setText(label);
		chip->setCheckable(true);
		if (!tip.isEmpty())
			chip->setToolTip(tip);
		return chip;
	};
	auto makeRow = []() {
		QHBoxLayout* row = new QHBoxLayout();
		row->setContentsMargins(0, 0, 0, 0);
		row->setSpacing(6);
		return row;
	};

	QVBoxLayout* column = new QVBoxLayout(this);
	column->setContentsMargins(4, 2, 4, 2);
	column->setSpacing(6);
	// A phone wraps a row onto further lines when the skin's chips are wide.
	auto addRow = [this, column](QHBoxLayout* row) {
		row->addStretch(1);
		if (QWidget* wrapped = PhoneReflow::wrap(row, this, 6, 6))
			column->addWidget(wrapped);
		else
			column->addLayout(row);
	};

	// The algorithm. TPDF, NJAD and Naturalize are the names the line itself
	// writes (two of them Airwindows' product names), so they stay as they
	// are in every language; only Off is a word.
	struct AlgorithmChoice
	{
		DitherAlgorithm algorithm;
		QString label;
		QString tip;
	};
	const AlgorithmChoice algorithms[] = {
		{ DitherAlgorithm::Off, tr("Off"), tr("No dither") },
		{ DitherAlgorithm::Tpdf, QStringLiteral("TPDF"),
			tr("Triangular dither, the textbook method. It turns quantization distortion into a steady noise floor.") },
		{ DitherAlgorithm::Njad, QStringLiteral("NJAD"),
			tr("Airwindows NotJustAnotherDither. No random noise: it pushes the rounding error toward high "
			   "frequencies by feeding it back. Low-level harmonics stay partly audible.") },
		{ DitherAlgorithm::Naturalize, QStringLiteral("Naturalize"),
			tr("Airwindows NaturalizeDither. It rounds with a small random offset. Airwindows ships it at "
			   "24 bits only; other depths here use the same method at that depth.") },
	};
	algorithmGroup = new QButtonGroup(this);
	algorithmGroup->setExclusive(true);
	QHBoxLayout* algorithmRow = makeRow();
	for (const AlgorithmChoice& choice : algorithms)
	{
		QToolButton* chip = makeChip(choice.label, choice.tip);
		chip->setChecked(model.algorithm() == choice.algorithm);
		algorithmGroup->addButton(chip, static_cast<int>(choice.algorithm));
		algorithmRow->addWidget(chip);
	}
	addRow(algorithmRow);

	// The depth. A depth the line writes outside Auto/16/24 gets a chip of
	// its own, checked, so the card never hides what the file says.
	depthGroup = new QButtonGroup(this);
	depthGroup->setExclusive(true);
	QHBoxLayout* depthRow = makeRow();
	for (unsigned depth : model.depthChoices())
	{
		QToolButton* chip = depth == 0
			? makeChip(tr("Auto"), tr("Follows the depth the device receives; does nothing when the device takes float samples"))
			: makeChip(tr("%1 bit").arg(depth), QString());
		chip->setChecked(model.depth() == depth);
		depthGroup->addButton(chip, static_cast<int>(depth));
		depthRow->addWidget(chip);
		if (depth != 0 && depth == model.extraDepth())
			writtenDepthChip = chip;
	}
	addRow(depthRow);

	// Where the line sits in the file does not matter to the engine; the
	// one muted line says so instead of a warning.
	QLabel* note = new QLabel(tr("Runs after every other filter, on every output channel."), this);
	note->setObjectName(QStringLiteral("DitherNote"));
	note->setWordWrap(true);
	column->addWidget(note);

	syncDepthRow();

	// Clicks, not toggles: the checks set above while loading must not write
	// the line, and an exclusive group's toggles also reach the chip it
	// unchecks.
	connect(algorithmGroup, &QButtonGroup::idClicked, this, &DitherCardEditor::algorithmClicked);
	connect(depthGroup, &QButtonGroup::idClicked, this, &DitherCardEditor::depthClicked);
}

void DitherCardEditor::store(QString& command, QString& parameters)
{
	command = QStringLiteral("Dither");
	parameters = model.serialize();
}

void DitherCardEditor::algorithmClicked(int id)
{
	const DitherAlgorithm algorithm = static_cast<DitherAlgorithm>(id);
	// A click on the checked chip of an exclusive group changes nothing.
	if (algorithm == model.algorithm())
		return;
	model.setAlgorithm(algorithm);
	syncDepthRow();
	emit updateModel();
}

void DitherCardEditor::depthClicked(int id)
{
	const unsigned depth = static_cast<unsigned>(id);
	if (depth == model.depth())
		return;
	model.setDepth(depth);
	if (writtenDepthChip != nullptr && model.extraDepth() == 0)
	{
		// The written depth is no longer offered. Its chip is not the one
		// clicked, but the group has just unchecked it, so it leaves through
		// deleteLater instead of being deleted inside that signal's reach.
		depthGroup->removeButton(writtenDepthChip);
		writtenDepthChip->hide();
		writtenDepthChip->deleteLater();
		writtenDepthChip = nullptr;
	}
	emit updateModel();
}

void DitherCardEditor::syncDepthRow()
{
	const bool applies = model.depthApplies();
	for (QAbstractButton* chip : depthGroup->buttons())
		chip->setEnabled(applies);
}

#include "FilterCardEditorRegistry.h"

namespace
{
// A line the engine refuses ("Dither: Foo", "Dither: TPDF 40") keeps the raw
// body, which shows it as written, instead of chips that would rewrite it.
bool acceptsDitherLine(const QString&, const QString& parameters)
{
	return DitherCardModel::accepts(parameters);
}
}

REGISTER_FILTER_CARD_EDITOR(Dither, [](FilterTable*, const QString&, const QString& parameters) -> IFilterGUI* {
	return new DitherCardEditor(parameters);
}, false, acceptsDitherLine)
