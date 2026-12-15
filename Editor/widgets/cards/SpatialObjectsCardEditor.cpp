/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "SpatialObjectsCardEditor.h"

#include <QButtonGroup>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QToolButton>

#include "Editor/FilterTable.h"
#include "Editor/SkinManager.h"
#include "Editor/phone/PhoneReflow.h"
#include "Editor/skins/ISkin.h"
#include "Editor/widgets/SpatialFieldView.h"
#include "devices/AbstractAPOInfo.h"

namespace
{
	using eapo::ipc::spatial::State;

	// The two strengths the low-end row offers. Zero, the default, is no
	// chip checked.
	constexpr double lowEndLight = 0.5;
	constexpr double lowEndFull = 1.0;

	bool galleryPictures = false;

	// A chip's strength travels as its group id.
	int idOf(double strength)
	{
		return qRound(strength * 1000.0);
	}
}

SpatialObjectsCardEditor::SpatialObjectsCardEditor(FilterTable* table, const QString& parameters, QWidget* parent)
	: IFilterGUI(parent)
{
	setObjectName(QStringLiteral("SpatialObjectsCardEditor"));
	setAttribute(Qt::WA_StyledBackground, true);

	model.load(parameters);

	// Every choice is a chip in the Stage card's grammar: the skins dress
	// SpatialChip in the same selector groups as StageChip.
	auto makeChip = [this](const QString& label, const QString& tip) {
		QToolButton* chip = new QToolButton(this);
		chip->setObjectName(QStringLiteral("SpatialChip"));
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

	const bool phone = PhoneReflow::cards();
	// One grid, packed to the left edge. The layout chips take the full
	// width on top; under them the low-end row and what the engine says
	// stand in front of the field, so the card is no wider than its widest
	// row and fits the narrow list.
	QHBoxLayout* outer = new QHBoxLayout(this);
	outer->setContentsMargins(4, 2, 4, 2);
	outer->setSpacing(0);
	QGridLayout* grid = new QGridLayout();
	grid->setContentsMargins(0, 0, 0, 0);
	grid->setHorizontalSpacing(10);
	grid->setVerticalSpacing(6);
	int gridRow = 0;
	auto addRow = [this, grid, phone, &gridRow](const FieldCaptionText& name, QHBoxLayout* row, int span) {
		QLabel* caption = new QLabel(SkinManager::instance()->fieldCaption(name), this);
		caption->setObjectName(QStringLiteral("SpatialFieldCaption"));
		row->addStretch(1);
		if (phone)
			grid->addWidget(caption, gridRow++, 0, Qt::AlignLeft | Qt::AlignVCenter);
		else
			grid->addWidget(caption, gridRow, 0, Qt::AlignRight | Qt::AlignVCenter);
		if (QWidget* wrapped = PhoneReflow::wrap(row, this, 6, 6))
			grid->addWidget(wrapped, gridRow++, 0);
		else
			grid->addLayout(row, gridRow++, phone ? 0 : 1, 1, phone ? 1 : span);
	};

	// The layout. The names are the ones the line writes and the ones
	// printed on receivers, so they stay as they are in every language.
	layoutGroup = new QButtonGroup(this);
	layoutGroup->setExclusive(true);
	QHBoxLayout* layoutRow = makeRow();
	for (const QString& name : SpatialObjectsCardModel::layoutChoices())
	{
		QToolButton* chip = makeChip(name, QString());
		chip->setProperty("layoutName", name);
		// Read out with its row: "5.1" alone says little to a screen reader.
		chip->setAccessibleName(tr("Layout") + QLatin1Char(' ') + name);
		chip->setChecked(model.hasLayout() && !model.customLayout() && model.layoutName() == name);
		layoutGroup->addButton(chip);
		layoutRow->addWidget(chip);
	}
	if (model.customLayout())
	{
		// Speakers the line wrote itself get a chip of their own, checked,
		// until a named layout replaces them.
		//: Chip on the SpatialObjects card for a speaker layout the
		//: configuration line lists itself; %n is the number of speakers.
		writtenLayoutChip = makeChip(tr("%n speakers", nullptr, static_cast<int>(model.speakers().size())),
			tr("The speakers this line lists. Choosing another layout replaces them."));
		writtenLayoutChip->setChecked(true);
		layoutGroup->addButton(writtenLayoutChip);
	}
	//: Caption in front of the SpatialObjects card's layout chips (5.1,
	//: 7.1.4): the speakers the objects are rendered to.
	addRow({ QStringLiteral("LAYOUT"), tr("Layout") }, layoutRow, 2);
	if (writtenLayoutChip != nullptr)
	{
		// On a line of its own under the named layouts: beside them the row
		// would be wider than the narrow list.
		QHBoxLayout* writtenRow = makeRow();
		writtenRow->addWidget(writtenLayoutChip);
		writtenRow->addStretch(1);
		grid->addLayout(writtenRow, gridRow++, phone ? 0 : 1, 1, phone ? 1 : 2);
	}

	// The low-end correction. Neither chip checked is off, the default, so
	// there is no Off chip; a click on the checked chip turns it off.
	lowEndGroup = new QButtonGroup(this);
	lowEndGroup->setExclusive(false);
	QHBoxLayout* lowEndRow = makeRow();
	const QString lowEndTip = tr("Evens out the bass of sounds placed between speakers, which otherwise comes out "
		"a little louder than the rest.");
	struct LowEndChoice
	{
		double strength = 0.0;
		QString label;
	};
	QList<LowEndChoice> lowEnds{
		//: Chip on the SpatialObjects card: half-strength low-end correction.
		{ lowEndLight, tr("Light") },
		//: Chip on the SpatialObjects card: full-strength low-end correction.
		{ lowEndFull, tr("Full") },
	};
	const double written = model.lowFrequency();
	if (written > 0.0 && idOf(written) != idOf(lowEndLight) && idOf(written) != idOf(lowEndFull))
		lowEnds.append({ written, QLocale().toString(written, 'g', 3) });
	for (const LowEndChoice& choice : lowEnds)
	{
		QToolButton* chip = makeChip(choice.label, lowEndTip);
		// A one-word chip, one character in some languages, is read out with
		// its row's name.
		chip->setAccessibleName(tr("Low end") + QLatin1Char(' ') + choice.label);
		chip->setChecked(idOf(written) == idOf(choice.strength));
		lowEndGroup->addButton(chip, idOf(choice.strength));
		lowEndRow->addWidget(chip);
	}
	//: Caption in front of the SpatialObjects card's low-end chips (Light,
	//: Full): how strongly the bass between speakers is evened out.
	const int bandRow = gridRow;
	addRow({ QStringLiteral("LOW END"), tr("Low end") }, lowEndRow, 1);

	// Levels the line sets. There is no control for them here, so the card
	// says them rather than hide them.
	levels = new QLabel(this);
	levels->setObjectName(QStringLiteral("SpatialStatus"));
	grid->addWidget(levels, gridRow++, 0, 1, phone ? 1 : 2);

	status = new QLabel(this);
	status->setObjectName(QStringLiteral("SpatialStatus"));
	status->setWordWrap(true);
	grid->addWidget(status, gridRow++, 0, 1, phone ? 1 : 2);

	validation = new QLabel(this);
	validation->setObjectName(QStringLiteral("CardValidationMessage"));
	validation->setWordWrap(true);
	grid->addWidget(validation, gridRow++, 0, 1, phone ? 1 : 2);

	grid->setRowStretch(gridRow, 1);

	field = new SpatialFieldView(this);
	if (table != nullptr)
	{
		if (const std::shared_ptr<AbstractAPOInfo> device = table->getSelectedDevice())
			field->setEndpoint(QString::fromStdWString(device->getDeviceGuid()));
	}

	if (phone)
	{
		// A phone stacks the field under the rows.
		grid->addWidget(field, gridRow + 1, 0, Qt::AlignLeft);
		grid->setColumnStretch(0, 1);
		outer->addLayout(grid, 1);
	}
	else
	{
		// The field stands in the band that starts at the low-end row. The
		// column in front of it is as wide as the two low-end chips, and the
		// sentences under them wrap to that width.
		grid->addWidget(field, bandRow, 2, gridRow - bandRow + 1, 1, Qt::AlignTop | Qt::AlignLeft);
		grid->setColumnMinimumWidth(1, 220);
		outer->addLayout(grid);
		outer->addStretch(1);
	}

	syncField();
	if (galleryPictures && model.error().isEmpty())
	{
		eapo::ipc::spatial::Snapshot picture;
		if (model.customLayout())
			picture.state = State::SystemPlays;
		else if (model.layoutName() == QLatin1String("7.1.4"))
			picture = eapo::ipc::spatial::demoSnapshot(1.3);
		else if (model.layoutName() == QLatin1String("9.1.6"))
			picture = eapo::ipc::spatial::demoSnapshot(2.9);
		field->setSnapshot(picture);
	}
	syncStatus();

	// Clicks, not toggles: the checks set while loading must not write the
	// line.
	connect(layoutGroup, &QButtonGroup::buttonClicked, this, &SpatialObjectsCardEditor::layoutClicked);
	connect(lowEndGroup, &QButtonGroup::buttonClicked, this, &SpatialObjectsCardEditor::lowEndClicked);
	connect(field, &SpatialFieldView::statusChanged, this, &SpatialObjectsCardEditor::syncStatus);
}

void SpatialObjectsCardEditor::useGalleryPictures()
{
	galleryPictures = true;
}

void SpatialObjectsCardEditor::store(QString& command, QString& parameters)
{
	command = QStringLiteral("SpatialObjects");
	parameters = model.serialize();
}

void SpatialObjectsCardEditor::layoutClicked(QAbstractButton* chip)
{
	if (chip == writtenLayoutChip)
		return;
	const QString name = chip->property("layoutName").toString();
	// A click on the checked chip changes nothing, unless the line is one
	// the engine refuses: then it writes the line the chips show.
	if (model.error().isEmpty() && !model.customLayout() && model.hasLayout() && model.layoutName() == name)
		return;
	model.setLayout(name);
	if (writtenLayoutChip != nullptr)
	{
		// The written speakers are gone. The group has just unchecked their
		// chip, so it leaves through deleteLater, outside this signal.
		layoutGroup->removeButton(writtenLayoutChip);
		writtenLayoutChip->hide();
		writtenLayoutChip->deleteLater();
		writtenLayoutChip = nullptr;
	}
	syncField();
	commit();
}

void SpatialObjectsCardEditor::lowEndClicked(QAbstractButton* chip)
{
	// The row holds at most one checked chip; unchecking it is off.
	for (QAbstractButton* other : lowEndGroup->buttons())
		if (other != chip)
			other->setChecked(false);
	model.setLowFrequency(chip->isChecked() ? lowEndGroup->id(chip) / 1000.0 : 0.0);
	commit();
}

void SpatialObjectsCardEditor::syncField()
{
	QList<SpatialFieldView::LayoutSpeaker> speakers;
	for (const SpatialObjectsCardModel::Speaker& speaker : model.speakers())
		speakers.append({ speaker.name, speaker.azimuth, speaker.elevation, speaker.lfe });
	field->setSpeakers(speakers);
}

void SpatialObjectsCardEditor::syncStatus()
{
	// Levels: only the ones the line sets.
	QStringList parts;
	auto level = [&parts](const QString& name, double db) {
		if (db != 0.0)
			parts.append(QStringLiteral("%1 %2 dB").arg(name, QLocale().toString(db, 'f', 1)));
	};
	//: Names of the three levels a SpatialObjects line can set, shown as
	//: "All -3.0 dB" when the line sets one.
	level(tr("All"), model.gainDb());
	level(tr("Bed"), model.bedDb());
	level(tr("Objects"), model.objectsDb());
	levels->setText(parts.join(QStringLiteral("   ")));
	levels->setVisible(!parts.isEmpty());

	// What the engine is doing, once. A refused line says only that.
	QString fact;
	QString problem = model.error();
	// A switched-off row is not rendered, so there is nothing to report.
	if (problem.isEmpty() && isEnabled() && field->published())
	{
		const eapo::ipc::spatial::Snapshot& snapshot = field->snapshot();
		switch (snapshot.state)
		{
		case State::Receiving:
		{
			int moving = 0;
			const uint32_t shown = qMin(snapshot.objectCount, eapo::ipc::spatial::maxObjects);
			for (uint32_t i = 0; i < shown; ++i)
				moving += snapshot.objects[i].type == 1 ? 1 : 0;
			const int bed = static_cast<int>(snapshot.totalObjects) - moving;
			//: Status of the SpatialObjects card while a game plays: how
			//: many sounds move and how many belong to the fixed channel bed.
			fact = tr("%1 moving, %2 in the bed").arg(moving).arg(qMax(0, bed));
			break;
		}
		case State::Idle:
			fact = tr("No spatial sound is arriving. Windows sends it once spatial sound is turned on "
				"for this device and a game or app uses it.");
			break;
		case State::SystemPlays:
			problem = tr("Windows is playing the spatial sound itself. This line could not match it to "
				"the device's sample rate or buffer length.");
			break;
		case State::OtherDevice:
			problem = tr("Another device is rendering the spatial sound. One device can at a time.");
			break;
		case State::UnknownBuild:
			problem = tr("This version of Windows is not supported yet, so Windows plays the spatial "
				"sound itself.");
			break;
		case State::Unavailable:
			problem = tr("Spatial sound cannot be read on this PC, so Windows plays it itself.");
			break;
		}
	}
	status->setText(fact);
	status->setVisible(!fact.isEmpty());
	validation->setText(problem);
	validation->setVisible(!problem.isEmpty());
}

void SpatialObjectsCardEditor::changeEvent(QEvent* event)
{
	IFilterGUI::changeEvent(event);
	if (event->type() == QEvent::EnabledChange && status != nullptr)
		syncStatus();
}

void SpatialObjectsCardEditor::commit()
{
	// Every edit writes a canonical line, so the engine's message is gone.
	syncStatus();
	emit updateModel();
}

#include "FilterCardEditorRegistry.h"

// Every SpatialObjects line opens the card, a refused one included.
REGISTER_FILTER_CARD_EDITOR(SpatialObjects, [](FilterTable* table, const QString&, const QString& parameters) -> IFilterGUI* {
	return new SpatialObjectsCardEditor(table, parameters);
})
