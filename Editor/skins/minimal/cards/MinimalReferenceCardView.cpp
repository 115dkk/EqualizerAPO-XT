/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "MinimalReferenceCardView.h"

#include <QAbstractButton>
#include <QEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

#include "Editor/skins/shared/SkinPaint.h"
#include "Editor/widgets/ElidedLabel.h"

namespace
{
// The engraved command token for a host action: uppercase mono words are the
// terminal's grammar, so they stay untranslated; the host's tooltips carry
// the translated explanation. Browse's LOCATE recovery swap happens in
// applyState because it depends on the state. The Subwoofer Routing card's
// panel is its full editor, so its OpenPanel word is EDITOR.
QString commandToken(ReferenceCardView::ActionRole role, ReferenceCardKind kind)
{
	switch (role)
	{
	case ReferenceCardView::ActionRole::Browse:
		return QStringLiteral("BROWSE");
	case ReferenceCardView::ActionRole::OpenTarget:
		return QStringLiteral("OPEN");
	case ReferenceCardView::ActionRole::Import:
		return QStringLiteral("IMPORT");
	case ReferenceCardView::ActionRole::OpenPanel:
		return kind == ReferenceCardKind::Subwoofer
			? QStringLiteral("EDITOR") : QStringLiteral("PANEL");
	case ReferenceCardView::ActionRole::Options:
		return QStringLiteral("OPT");
	case ReferenceCardView::ActionRole::EditPath:
		return QStringLiteral("EDIT");
	case ReferenceCardView::ActionRole::Preset:
		return QStringLiteral("PRESET");
	case ReferenceCardView::ActionRole::Parameters:
		return QStringLiteral("PARAMETERS");
	}
	return QString();
}
}

MinimalReferenceCardView::MinimalReferenceCardView(ReferenceCardKind kind, QWidget* parent)
	: ReferenceCardView(parent), cardKind(kind)
{
	// The state's kind (mirrored as the refKind property by the base) is all
	// the differentiation this skin wants: Include, Convolution and VST are
	// deliberately the same one-line grammar (constitution). The one word
	// that follows the kind is the OpenPanel command (commandToken).

	QWidget* page = contentWidget();
	// One printed line; a second one exists only for a loaded VST unit in a
	// Modern row (updateRowArrangement) and is empty everywhere else, where
	// an empty box layout takes neither height nor spacing.
	// A convolution readout of five values takes that line in a row too.
	QVBoxLayout* pageLayout = new QVBoxLayout(page);
	pageLayout->setContentsMargins(0, 0, 0, 0);
	pageLayout->setSpacing(0);
	lineLayout = new QHBoxLayout();
	lineLayout->setContentsMargins(0, 0, 0, 0);
	lineLayout->setSpacing(10);
	pageLayout->addLayout(lineLayout);
	wiringLayout = new QHBoxLayout();
	wiringLayout->setContentsMargins(0, 0, 0, 0);
	wiringLayout->setSpacing(10);
	pageLayout->addLayout(wiringLayout);
	rowStatusLabel = new QLabel(page);
	rowStatusLabel->setObjectName(QStringLiteral("MinimalRefStatus"));
	rowStatusLabel->setWordWrap(true);
	rowStatusLabel->setContentsMargins(0, 2, 0, 0);
	rowStatusLabel->setVisible(false);
	pageLayout->addWidget(rowStatusLabel);

	// The path prints container-first, the way a terminal prints one: the
	// as-written location prefix ("Surround\") in muted ink, then the payload
	// as the line's brightest ink, adjacent - one path, two inks. A folder
	// printed after (or under) the file would invert the containment.
	pathLayout = new QHBoxLayout();
	pathLayout->setContentsMargins(0, 0, 0, 0);
	pathLayout->setSpacing(0);

	// Location prefix: the least defended column on the line - it shrinks
	// (and paint-time elides) first because its full text survives in the
	// tooltip.
	dirLabel = new ElidedLabel(page);
	dirLabel->setObjectName(QStringLiteral("MinimalRefDir"));
	dirLabel->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
	dirLabel->setVisible(false);
	pathLayout->addWidget(dirLabel, 0, Qt::AlignVCenter);

	// Payload: the line's data and its brightest ink. Maximum size policy
	// packs it at its natural width and lets the layout compress it when the
	// line runs out of columns; ElidedLabel then middle-elides at paint time
	// (keeping the extension tail) and carries the full text as tooltip.
	nameLabel = new ElidedLabel(page);
	nameLabel->setObjectName(QStringLiteral("MinimalRefName"));
	nameLabel->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
	installNameActivation(nameLabel);
	pathLayout->addWidget(nameLabel, 0, Qt::AlignVCenter);

	lineLayout->addLayout(pathLayout);

	// The broken-reference marker: an inverted block token (fg/bg swap).
	missingToken = new QLabel(QStringLiteral("MISSING"), page);
	missingToken->setObjectName(QStringLiteral("MinimalRefMissing"));
	missingToken->setAttribute(Qt::WA_StyledBackground, true);
	missingToken->setVisible(false);
	lineLayout->addWidget(missingToken, 0, Qt::AlignVCenter);

	// Whether the file exists is not known yet (audit #467 TD-59): a muted
	// token in the MISSING slot behind the dashed hairline this skin draws
	// around what has no verified substance. Not the inverted block - that
	// is the line's strongest mark, and nothing has been found wrong.
	checkingToken = new QLabel(tr("Checking...").toUpper(), page);
	checkingToken->setObjectName(QStringLiteral("MinimalRefChecking"));
	checkingToken->setAttribute(Qt::WA_StyledBackground, true);
	checkingToken->setVisible(false);
	lineLayout->addWidget(checkingToken, 0, Qt::AlignVCenter);

	// Bare mono tokens: the format (VST2/VST3) and the ABS portability
	// marker. Print, not pills.
	formatToken = new QLabel(page);
	formatToken->setObjectName(QStringLiteral("MinimalRefFormat"));
	formatToken->setVisible(false);
	lineLayout->addWidget(formatToken, 0, Qt::AlignVCenter);

	absToken = new QLabel(QStringLiteral("ABS"), page);
	absToken->setObjectName(QStringLiteral("MinimalRefAbs"));
	absToken->setVisible(false);
	lineLayout->addWidget(absToken, 0, Qt::AlignVCenter);

	// Measured facts in muted mono. Numbers never elide: a truncated figure
	// is misinformation, so this stays a plain label with its natural width.
	readoutLabel = new QLabel(page);
	readoutLabel->setObjectName(QStringLiteral("MinimalRefReadout"));
	readoutLabel->setVisible(false);
	lineLayout->addWidget(readoutLabel, 0, Qt::AlignVCenter);

	// Host status folded into the line as a "!"-prefixed diagnostic. Tail
	// elide keeps the marker and the message head; the tooltip has the rest.
	statusLabel = new ElidedLabel(page);
	statusLabel->setObjectName(QStringLiteral("MinimalRefStatus"));
	statusLabel->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
	statusLabel->setElideMode(Qt::ElideRight);
	statusLabel->setVisible(false);
	lineLayout->addWidget(statusLabel, 0, Qt::AlignVCenter);

	// Slack collector: the commands sit at the line's end, everything else
	// packs to the left like a printed line.
	lineLayout->addStretch(1);
}

void MinimalReferenceCardView::placeActionButton(ActionRole role, QAbstractButton* button)
{
	button->setParent(contentWidget());
	// Re-engrave the host's pictogram button as a terminal command word: in
	// this skin a glyph must carry information, and these words do it better.
	// Text and icon are presentation (the view's), while behavior, enabled
	// state, visibility and the translated tooltip remain the host's.
	button->setProperty("minimalRefCommand", true);
	button->setText(commandToken(role, cardKind));
	button->setIcon(QIcon());
	QToolButton* toolButton = qobject_cast<QToolButton*>(button);
	if (toolButton != nullptr)
		toolButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
	// Before the slack collector: the line still ends with the commands,
	// but packed to the left with the rest of the print instead of flushed
	// to the terminal's right edge.
	lineLayout->insertWidget(lineLayout->count() - 1, button, 0, Qt::AlignVCenter);
	repolish(button);
	// The floor below is measured in the button's font, which can still
	// change after the first state: a host that builds its card before the
	// row joins the window (Subwoofer Routing) gets the final font only then.
	button->installEventFilter(this);
}

bool MinimalReferenceCardView::eventFilter(QObject* watched, QEvent* event)
{
	if (watched == busStrip && busStrip != nullptr
		&& (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent))
		updateRowArrangement();
	if (event->type() == QEvent::FontChange)
	{
		for (ActionRole role : {ActionRole::Browse, ActionRole::OpenTarget, ActionRole::Import,
			ActionRole::OpenPanel, ActionRole::Preset, ActionRole::Options, ActionRole::EditPath})
		{
			if (watched == actionButton(role))
			{
				restateCommandFloors();
				break;
			}
		}
	}
	return ReferenceCardView::eventFilter(watched, event);
}

void MinimalReferenceCardView::placeBusStrip(QWidget* strip)
{
	// The line reads on: path, tokens, readout, then the bus expression,
	// still one printed line - data first, diagnostics after, commands at
	// the end. The strip paints its own terminal grammar.
	strip->setParent(contentWidget());
	lineLayout->insertWidget(lineLayout->indexOf(statusLabel), strip, 0, Qt::AlignVCenter);
	busStrip = strip;
	// The host shows and hides the strip; a row follows that visibility.
	strip->installEventFilter(this);
	updateRowArrangement();
}

void MinimalReferenceCardView::addLeadingWidget(QWidget* widget)
{
	widget->setParent(contentWidget());
	// Part of the reference grammar ("<channel> <file>"), so it leads the
	// line. The property turns it into this skin's selector idiom: a caption
	// wearing a caret - transparent on the strip, 1px underline, accent only
	// while open/focused (see precision_*.qss).
	widget->setProperty("minimalRefSelector", true);
	lineLayout->insertWidget(leadingIndex, widget, 0, Qt::AlignVCenter);
	++leadingIndex;
	repolish(widget);
}

void MinimalReferenceCardView::applyState(const ReferenceCardState& state)
{
	nameLabel->setFullText(state.name);
	if (!state.fullPath.isEmpty())
		nameLabel->setToolTip(state.fullPath);
	// While the reference is broken the payload's information is not there,
	// so its ink drops to secondary and the inverted MISSING block carries
	// the emphasis - state as ink, not decoration.
	nameLabel->setProperty("refMissing", state.missing);
	nameLabel->setProperty("refChecking", state.checking);
	repolish(nameLabel);

	missingToken->setVisible(state.missing);
	checkingToken->setVisible(state.checking);

	formatToken->setVisible(!state.formatBadge.isEmpty());
	formatToken->setText(state.formatBadge);

	absToken->setVisible(state.absolutePath && !state.missing && !state.checking);

	dirLabel->setVisible(!state.directory.isEmpty());
	dirLabel->setFullText(state.locationPrefix());

	readoutLabel->setVisible(!state.readout.isEmpty());
	readoutValues = state.readout.size();
	// Two-space runs are the terminal's column separator; the middle dot is
	// reserved for "no meaning" in this skin.
	readoutLabel->setText(state.readout.join(QStringLiteral("  ")));

	// Diagnostic grammar: "!" warns, "!!" is critical. The marker states the
	// severity in pure text; the ink tag (QSS severity property) repeats it
	// in colour, like the analysis chips.
	statusLine.clear();
	if (!state.statusText.isEmpty())
	{
		const QString marker = state.statusSeverity == ReferenceCardState::Severity::Critical
			? QStringLiteral("!!") : QStringLiteral("!");
		statusLine = marker + QLatin1Char(' ') + state.statusText;
	}
	statusSeverity = referenceCardSeverityName(state.statusSeverity);
	restateStatus();

	// The Browse command doubles as the Locate recovery entry while the
	// reference is broken. Same condition the hosts use for their translated
	// "Locate..." label; the token is the terminal's word for it, the host's
	// tooltip keeps the translated explanation.
	if (QAbstractButton* browse = actionButton(ActionRole::Browse))
		browse->setText(locateMode()
			? QStringLiteral("LOCATE") : QStringLiteral("BROWSE"));

	// Command words never give way: the sheet declares min-width: 0 for
	// compactness, which lets layout pressure (the VST bus expression is a
	// wide, unshrinkable neighbour) crush the engravings into ellipses. A
	// clipped command carries nothing, while the data columns elide into
	// tooltips - so the floor is restated from each engraved word, after
	// the state pass that may have swapped BROWSE for LOCATE.
	restateCommandFloors();
	restateNameFloor();
	updateRowArrangement();
}

void MinimalReferenceCardView::setInlineRow(bool inlineRow)
{
	if (inRow == inlineRow)
		return;
	inRow = inlineRow;
	restateNameFloor();
	restateStatus();
	updateRowArrangement();
}

void MinimalReferenceCardView::restateStatus()
{
	// A card folds the status into its one printed line, tail-elided with
	// the tooltip behind it. Across a row that line also holds the name and
	// the commands, so the sentence was cut and took the name down to its
	// floor; in a row the sentence prints whole on its own line instead.
	const bool hasStatus = !statusLine.isEmpty();
	statusLabel->setVisible(hasStatus && !inRow);
	rowStatusLabel->setVisible(hasStatus && inRow);
	if (hasStatus)
	{
		statusLabel->setFullText(statusLine);
		rowStatusLabel->setText(statusLine);
		rowStatusLabel->setToolTip(statusLine);
	}
	for (QLabel* label : { static_cast<QLabel*>(statusLabel), rowStatusLabel })
	{
		label->setProperty("severity", statusSeverity);
		repolish(label);
	}
}

void MinimalReferenceCardView::updateRowArrangement()
{
	// A loaded VST unit says on one line its path, name, format, bus
	// expression, status and commands; across a 960 px row that overflowed
	// (the Auto expression scrolled sideways) or squeezed the name. In a row
	// it prints two lines: identity, status and commands on the first, the
	// location prefix, the bus expression and the readout on the second. A
	// unit that is not loaded has no format token and keeps its one line.
	// A convolution readout of five values (a file converted to the device
	// rate shows both rates and the added time beside the channel count)
	// does not fit beside the name and the commands either; in a row it
	// prints alone on the second line. Numbers never elide, so it moves.
	const bool wiring = inRow && busStrip != nullptr && !busStrip->isHidden() && !formatToken->isHidden();
	const bool longReadout = inRow && readoutValues >= 5
		&& (cardKind == ReferenceCardKind::Convolution || cardKind == ReferenceCardKind::MultiConvolution);
	const RowLines wanted = wiring ? RowLines::Wiring : longReadout ? RowLines::Readout : RowLines::One;
	if (wanted == rowLines)
		return;
	if (rowLines != RowLines::One)
	{
		// The layout items go; the widgets they held move back to line 1.
		while (QLayoutItem* item = wiringLayout->takeAt(0))
			delete item;
		wiringLayout->setContentsMargins(0, 0, 0, 0);
		const int status = lineLayout->indexOf(statusLabel);
		lineLayout->insertWidget(status, readoutLabel, 0, Qt::AlignVCenter);
		if (rowLines == RowLines::Wiring)
		{
			pathLayout->insertWidget(0, dirLabel, 0, Qt::AlignVCenter);
			lineLayout->insertWidget(lineLayout->indexOf(statusLabel), busStrip, 0, Qt::AlignVCenter);
		}
	}
	rowLines = wanted;
	if (rowLines == RowLines::Wiring)
	{
		pathLayout->removeWidget(dirLabel);
		lineLayout->removeWidget(busStrip);
		lineLayout->removeWidget(readoutLabel);
		wiringLayout->setContentsMargins(0, 2, 0, 0);
		wiringLayout->addWidget(dirLabel, 0, Qt::AlignVCenter);
		wiringLayout->addWidget(busStrip, 0, Qt::AlignVCenter);
		wiringLayout->addWidget(readoutLabel, 0, Qt::AlignVCenter);
		wiringLayout->addStretch(1);
	}
	else if (rowLines == RowLines::Readout)
	{
		lineLayout->removeWidget(readoutLabel);
		wiringLayout->setContentsMargins(0, 2, 0, 0);
		wiringLayout->addWidget(readoutLabel, 0, Qt::AlignVCenter);
		wiringLayout->addStretch(1);
	}
}

void MinimalReferenceCardView::restateNameFloor()
{
	// Across one row the line competes with the left column and the name
	// cell, and a payload squeezed to a few characters says nothing. The
	// floor is the whole name or 12 characters of it, whichever is narrower;
	// past that the location prefix gives way first (it has no floor), and
	// the name elides only after it. A card keeps the old floor (none). The
	// Subwoofer Routing line has no floor either: its facts never elide and,
	// in the longer languages, fill the row beside its three commands.
	if (!inRow || cardKind == ReferenceCardKind::Subwoofer)
	{
		nameLabel->setMinimumWidth(0);
		return;
	}
	// The bold payload weight comes from the sheet, so measure the polished
	// font.
	nameLabel->ensurePolished();
	const QFontMetrics metrics = nameLabel->fontMetrics();
	const int whole = metrics.horizontalAdvance(nameLabel->fullText());
	const int twelve = metrics.horizontalAdvance(QString(12, QLatin1Char('0')))
		+ metrics.horizontalAdvance(QString(QChar(0x2026)));
	nameLabel->setMinimumWidth(qMin(whole, twelve) + 1);
}

void MinimalReferenceCardView::restateCommandFloors()
{
	for (ActionRole role : {ActionRole::Browse, ActionRole::OpenTarget, ActionRole::Import,
		ActionRole::OpenPanel, ActionRole::Preset, ActionRole::Options, ActionRole::EditPath})
	{
		QAbstractButton* button = actionButton(role);
		if (button != nullptr)
			button->setMinimumWidth(
				button->fontMetrics().horizontalAdvance(button->text()) + 16);
	}
}
