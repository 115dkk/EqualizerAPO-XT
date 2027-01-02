/*
    This file is part of EqualizerAPO-XT, a system-wide equalizer.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#include "ChipRow.h"
#include "StageCardEditor.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>

StageCardEditor::StageCardEditor(const QString& parameters, QWidget* parent)
	: IFilterGUI(parent)
{
	setObjectName(QStringLiteral("StageCardEditor"));
	setProperty("cardRole", QStringLiteral("root"));
	setAttribute(Qt::WA_StyledBackground, true);

	model.load(parameters);

	// The three stages are not flat peers: pre-mix and post-mix are the two
	// taps of the playback pipeline, in signal order, while capture belongs
	// to the recording pipeline. Two captioned lanes state that hierarchy,
	// and the chain arrow keeps the playback taps in processing order.
	QGridLayout* grid = new QGridLayout(this);
	grid->setContentsMargins(4, 2, 4, 2);
	grid->setHorizontalSpacing(10);
	grid->setVerticalSpacing(6);

	// A phone puts each lane's caption above its chips, and the chain wraps
	// onto a second line when the skin's chips are wide.
	ChipRows rows(this, grid, QStringLiteral("StageChip"), QStringLiteral("StageLaneCaption"));
	const bool phone = rows.phone();

	// One chip per engine stage. The property carries a stable QSS handle so a
	// skin can give each stage its own look without parsing the label text.
	auto makeChip = [this, &rows](const QString& token, const QString& label,
	                       const QString& property, const QString& tip) {
		QToolButton* chip = rows.chip(label, tip);
		chip->setChecked(model.isSelected(token));
		chip->setProperty("stage", property);
		connect(chip, &QToolButton::toggled, this, &StageCardEditor::chipToggled);
		chips.push_back({chip, token});
		return chip;
	};

	QLabel* playbackCaption = rows.caption(tr("Playback"));
	playbackCaption->setProperty("cardRole", QStringLiteral("laneCaption"));
	QHBoxLayout* playbackLane = ChipRows::row();
	playbackLane->addWidget(makeChip(QStringLiteral("pre-mix"), tr("Pre-mix"), QStringLiteral("pre"),
		tr("Apply in each program's stream, before Windows mixes them")));
	QLabel* chainArrow = new QLabel(QStringLiteral("→"), this);
	chainArrow->setObjectName(QStringLiteral("StageChainArrow"));
	chainArrow->setToolTip(tr("Signal order: pre-mix runs before the streams are mixed, post-mix after"));
	playbackLane->addWidget(chainArrow);
	playbackLane->addWidget(makeChip(QStringLiteral("post-mix"), tr("Post-mix"), QStringLiteral("post"),
		tr("Apply to the device's mixed output (the default stage)")));
	rows.addRow(playbackCaption, playbackLane);

	QLabel* recordingCaption = rows.caption(tr("Recording"));
	recordingCaption->setProperty("cardRole", QStringLiteral("laneCaption"));
	QHBoxLayout* recordingLane = ChipRows::row();
	recordingLane->addWidget(makeChip(QStringLiteral("capture"), tr("Capture"), QStringLiteral("capture"),
		tr("Apply to recording devices")));

	// Tokens outside the vocabulary select no stage but are kept as written;
	// an inert chip shows them so the user sees why the line may do nothing.
	if (!model.unknownTokens().isEmpty())
	{
		QToolButton* unknownChip = new QToolButton(this);
		unknownChip->setObjectName(QStringLiteral("StageChipUnknown"));
		unknownChip->setText(model.unknownTokens().join(QLatin1Char(' ')));
		unknownChip->setEnabled(false);
		unknownChip->setToolTip(tr("Selectors the engine does not recognize; they are kept as written"));
		recordingLane->addWidget(unknownChip);
	}
	rows.addRow(recordingCaption, recordingLane);

	// On a phone everything stands in the first column, which takes the
	// card's width so a chain that fits stays on one line.
	grid->setColumnStretch(phone ? 0 : 1, 1);
}

void StageCardEditor::store(QString& command, QString& parameters)
{
	command = QStringLiteral("Stage");
	parameters = model.serialize();
}

void StageCardEditor::chipToggled()
{
	for (const StageChip& chip : chips)
		model.setSelected(chip.token, chip.button->isChecked());
	emit updateModel();
}

#include "CardCreators.h"

IFilterGUI* CardEditors::createStage(FilterTable*, const QString&, const QString& parameters)
{
	return new StageCardEditor(parameters);
}
