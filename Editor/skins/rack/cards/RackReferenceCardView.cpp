/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	See RackReferenceCardView.h.
*/

#include "RackReferenceCardView.h"
#include "Editor/skins/rack/RackPalette.h"
#include "Editor/skins/rack/RackSkinDetail.h"
#include "Editor/skins/shared/SkinPaint.h"

#include <QAbstractButton>
#include <QEnterEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QPainter>
#include <QSpacerItem>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>

namespace
{
// The widest a readout window grows on a card; past it the readout elides.
constexpr int LcdCardMaxWidth = 320;

// Engraved function caption over the label strip, per reference kind.
// Hardware printing, never translated (rack.md: engravings are not UI
// strings). The Include caption echoes the PATCH designation the ear
// engraving and the patchbay jacks already give that unit type. A
// Subwoofer Routing unit holds a routing profile, not an impulse response.
QString captionForKind(ReferenceCardKind kind)
{
	if (kind == ReferenceCardKind::Include)
		return QStringLiteral("PATCH");
	if (kind == ReferenceCardKind::Vst)
		return QStringLiteral("MODULE");
	if (kind == ReferenceCardKind::Subwoofer)
		return QStringLiteral("PROFILE");
	return QStringLiteral("IR PROGRAM");
}
}

// ---- RackEngravedLabel -----------------------------------------------------

RackEngravedLabel::RackEngravedLabel(const SkinTokens& tokens, QWidget* parent)
	: QWidget(parent), skinTokens(tokens)
{
	// Preferred keeps the shrink flag, so elidable printing survives narrow
	// layouts instead of forcing a horizontal scrollbar (the 960px gate).
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

void RackEngravedLabel::setText(const QString& newText)
{
	if (text == newText)
		return;
	text = newText;
	updateGeometry();
	update();
}

void RackEngravedLabel::setInk(Ink newInk)
{
	if (ink == newInk)
		return;
	ink = newInk;
	update();
}

void RackEngravedLabel::setDimmed(bool newDimmed)
{
	if (dimmed == newDimmed)
		return;
	dimmed = newDimmed;
	update();
}

void RackEngravedLabel::setHotTrack(bool newHotTrack)
{
	if (hotTrack == newHotTrack)
		return;
	hotTrack = newHotTrack;
	update();
}

void RackEngravedLabel::setPixelSize(int newPixelSize)
{
	pixelSize = newPixelSize;
	updateGeometry();
	update();
}

void RackEngravedLabel::setLetterSpacing(qreal newLetterSpacing)
{
	letterSpacing = newLetterSpacing;
	updateGeometry();
	update();
}

void RackEngravedLabel::setBoldFace(bool newBoldFace)
{
	boldFace = newBoldFace;
	updateGeometry();
	update();
}

void RackEngravedLabel::setStamped(bool newStamped)
{
	stamped = newStamped;
	updateGeometry();
	update();
}

void RackEngravedLabel::setElideMode(Qt::TextElideMode newElideMode)
{
	elideMode = newElideMode;
	updateGeometry();
	update();
}

void RackEngravedLabel::setWordWrap(bool newWordWrap)
{
	wordWrap = newWordWrap;
	// A fixed vertical policy would cap the height at the one-line hint and
	// cut every line after the first; wrapped printing takes the height its
	// width needs.
	QSizePolicy policy(QSizePolicy::Preferred, wordWrap ? QSizePolicy::Preferred : QSizePolicy::Fixed);
	policy.setHeightForWidth(wordWrap);
	setSizePolicy(policy);
	updateGeometry();
	update();
}

void RackEngravedLabel::setMinimumCharacters(int count)
{
	minimumCharacters = qMax(0, count);
	updateGeometry();
}

QFont RackEngravedLabel::engraveFont() const
{
	// The letter-spaced DM Sans approximation of condensed engraving type
	// (rack.md), read from the live tokens at use time.
	QFont font(skinTokens.fontFamily);
	font.setPixelSize(pixelSize);
	font.setBold(boldFace);
	if (letterSpacing > 0.0)
		font.setLetterSpacing(QFont::AbsoluteSpacing, letterSpacing);
	return font;
}

QSize RackEngravedLabel::sizeHint() const
{
	const QFontMetrics metrics(engraveFont());
	int width = metrics.horizontalAdvance(text) + 2;
	int height = metrics.height() + 2;
	if (stamped)
	{
		width += 10;
		height += 2;
	}
	return QSize(width, height);
}

QSize RackEngravedLabel::minimumSizeHint() const
{
	QSize hint = sizeHint();
	// Elidable and wrapping printing must not let the full text dictate the
	// minimum.
	if (wordWrap || (elideMode != Qt::ElideNone && minimumCharacters == 0))
	{
		hint.setWidth(qMin(hint.width(), 28));
	}
	else if (elideMode != Qt::ElideNone && !stamped && text.size() > minimumCharacters)
	{
		// The floor that still shows minimumCharacters characters around the
		// ellipsis. Measured in fractional advances and rounded up, because
		// elidedText() compares fractional widths (see paintEvent); the extra
		// pixel keeps a rounding tie from dropping one more character.
		const QFontMetricsF metrics(engraveFont());
		const int head = (minimumCharacters + 1) / 2;
		const int tail = minimumCharacters - head;
		const QString ellipsis(QChar(0x2026));
		qreal kept = metrics.horizontalAdvance(ellipsis);
		if (elideMode == Qt::ElideMiddle)
			kept += metrics.horizontalAdvance(text.left(head)) + metrics.horizontalAdvance(text.right(tail));
		else if (elideMode == Qt::ElideLeft)
			kept += metrics.horizontalAdvance(text.right(minimumCharacters));
		else
			kept += metrics.horizontalAdvance(text.left(minimumCharacters));
		hint.setWidth(qMin(hint.width(), int(qCeil(kept)) + 3));
	}
	return hint;
}

bool RackEngravedLabel::hasHeightForWidth() const
{
	return wordWrap && !stamped;
}

int RackEngravedLabel::heightForWidth(int width) const
{
	if (!hasHeightForWidth())
		return QWidget::heightForWidth(width);
	// The same text rect paintEvent uses (1 px side insets), plus the
	// engraving's one-pixel relief pass below the last line.
	const QFontMetrics metrics(engraveFont());
	const QRect bounds = metrics.boundingRect(QRect(0, 0, qMax(1, width - 2), 0x7fff),
		Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, text);
	return qMax(bounds.height(), metrics.height()) + 2;
}

void RackEngravedLabel::paintEvent(QPaintEvent*)
{
	if (text.isEmpty())
		return;

	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	const SkinTokens& tokens = skinTokens;
	const bool dark = skinIsDark(tokens);

	QColor bodyInk;
	switch (ink)
	{
	case Ink::Muted:
		bodyInk = QColor(tokens.mutedText);
		break;
	case Ink::Warning:
		bodyInk = QColor(tokens.warning);
		break;
	case Ink::Danger:
		bodyInk = QColor(tokens.danger);
		break;
	case Ink::Body:
	default:
		bodyInk = QColor(tokens.text);
		break;
	}
	// The clickable identity warms amber under the hand - hover is answered
	// by the lamp grammar, never by a button lift.
	if (hotTrack && isEnabled() && underMouse())
		bodyInk = QColor(tokens.accent);

	int alpha = 255;
	if (!isEnabled())
		alpha = 90;   // powered-down unit: the printing fades with the plate
	else if (dimmed)
		alpha = 140;  // missing reference: readable, but receded
	bodyInk.setAlpha(alpha);

	const QFont font = engraveFont();
	painter.setFont(font);

	QRectF textRect = QRectF(rect()).adjusted(1, 0, -1, -1);
	int flags = Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine;
	if (wordWrap)
		flags = Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap;
	if (stamped)
	{
		textRect = QRectF(rect()).adjusted(5, 1, -5, -2);
		flags = Qt::AlignHCenter | Qt::AlignVCenter | Qt::TextSingleLine;
	}

	// Elide by the measure sizeHint() used. QFontMetrics rounds the
	// letter-spaced advance to whole pixels (example.txt at 14 px: 86.30 ->
	// 86), while elidedText() compares the fractional advance, so a label
	// given exactly its hint width elided on an otherwise empty plate. The
	// rounded-off remainder (under half a pixel) prints into the 1 px side
	// inset; a label squeezed below its hint still elides.
	QString shown = text;
	if (elideMode != Qt::ElideNone && !wordWrap)
	{
		const QFontMetrics metrics(font);
		if (metrics.horizontalAdvance(text) > int(textRect.width()))
			shown = metrics.elidedText(text, elideMode, int(textRect.width()));
	}

	// Stamped tags are printed wireframe outlines - no fill; on this plate
	// colour lives only in lamps and engravings.
	if (stamped)
	{
		painter.setPen(QPen(withAlpha(bodyInk, qMin(alpha, 200)), 1));
		painter.setBrush(Qt::NoBrush);
		painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -1.5), 1, 1);
	}

	// Rack's engraved-text double pass: the recess edge catching the
	// work light, then the body ink on top.
	QColor recess = RackPalette::EngraveRelief(dark);
	if (!isEnabled())
		recess.setAlpha(recess.alpha() / 2);
	RackSkinDetail::engraveText(painter, textRect, flags, shown, bodyInk, recess);
}

void RackEngravedLabel::enterEvent(QEnterEvent* event)
{
	QWidget::enterEvent(event);
	if (hotTrack)
		update();
}

void RackEngravedLabel::leaveEvent(QEvent* event)
{
	QWidget::leaveEvent(event);
	if (hotTrack)
		update();
}

// ---- RackStatusLamp --------------------------------------------------------

RackStatusLamp::RackStatusLamp(const SkinTokens& tokens, QWidget* parent)
	: QWidget(parent)
	, skinTokens(tokens)
	, litColor(tokens.accent2)
{
	setFixedSize(QSize(20, 20));
}

void RackStatusLamp::setLamp(const QColor& color, bool newLit)
{
	litColor = color;
	lit = newLit;
	update();
}

void RackStatusLamp::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	const SkinTokens& tokens = skinTokens;
	const bool dark = skinIsDark(tokens);
	const QPointF center = QRectF(rect()).center();
	const qreal radius = qMin(width(), height()) / 2.0 - 4.5;
	// Disabled row = powered-down unit: the lamp is off, the hardware stays.
	const bool on = lit && isEnabled();

	// Rack's panel lamp (bezel ring, halo while lit, gradient dome,
	// specular dot), its halo kept inside the widget.
	const qreal haloRadius = qMin(width(), height()) / 2.0 - 0.5;
	RackSkinDetail::paintLed(painter, center, radius, haloRadius, litColor, on, dark);
}

// ---- RackLcdWindow ---------------------------------------------------------

RackLcdWindow::RackLcdWindow(const SkinTokens& tokens, QWidget* parent)
	: QWidget(parent), skinTokens(tokens)
{
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	setMaximumWidth(LcdCardMaxWidth);
}

void RackLcdWindow::setSegments(const QString& newText)
{
	if (text == newText)
		return;
	text = newText;
	setToolTip(text);
	updateGeometry();
	update();
}

QFont RackLcdWindow::segmentFont() const
{
	QFont font(skinTokens.monoFontFamily);
	font.setPixelSize(11);
	font.setBold(true);
	font.setLetterSpacing(QFont::AbsoluteSpacing, 0.5);
	return font;
}

QString RackLcdWindow::displayText() const
{
	// Segment displays print caps; a case transform is presentation only, so
	// the host's (possibly translated) readout text stays untouched.
	return text.toUpper();
}

QSize RackLcdWindow::sizeHint() const
{
	const QFontMetrics metrics(segmentFont());
	return QSize(metrics.horizontalAdvance(displayText()) + 20, metrics.height() + 12);
}

void RackLcdWindow::setWholeText(bool newWholeText)
{
	if (wholeText == newWholeText)
		return;
	wholeText = newWholeText;
	// The card's 320 px cap would cut a long readout on its own (the French
	// subwoofer readout "... ATTEN. -14.5 DB" needs about 325 px), so a
	// display that may not be cut has no cap.
	setMaximumWidth(wholeText ? QWIDGETSIZE_MAX : LcdCardMaxWidth);
	updateGeometry();
}

QSize RackLcdWindow::minimumSizeHint() const
{
	if (wholeText)
		return sizeHint().boundedTo(maximumSize());
	return QSize(72, sizeHint().height());
}

void RackLcdWindow::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	const SkinTokens& tokens = skinTokens;
	const bool dark = skinIsDark(tokens);

	// The display-window clause: an LCD set into the plate keeps its dark
	// glass in BOTH modes. Same glass and segment inks as the card's
	// EditableValue display (rack sheets).
	const QRectF well = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
	painter.setPen(QPen(RackPalette::shadow(220), 1));
	painter.setBrush(RackPalette::LcdWellGlass);
	painter.drawRoundedRect(well, 2, 2);
	// Recessed depth: the glass top edge falls into the well's shadow, the
	// bottom bezel lip catches the work light (the valueScrub well's law).
	painter.setPen(QPen(RackPalette::shadow(160), 1));
	painter.drawLine(QPointF(well.left() + 2, well.top() + 1.5), QPointF(well.right() - 2, well.top() + 1.5));
	painter.setPen(QPen(RackPalette::GlassBezelLip(dark), 1));
	painter.drawLine(QPointF(well.left() + 2.5, well.bottom()), QPointF(well.right() - 2.5, well.bottom()));

	if (text.isEmpty())
		return;

	QColor segmentInk = RackPalette::SegmentBright(dark);
	if (!isEnabled())
		segmentInk = withAlpha(segmentInk, 70);  // powered-down display
	const QFont font = segmentFont();
	painter.setFont(font);
	const QFontMetrics metrics(font);
	const QRectF textRect = well.adjusted(9, 2, -9, -2);
	const QString shown = metrics.elidedText(displayText(), Qt::ElideRight, int(textRect.width()));
	painter.setPen(segmentInk);
	painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, shown);
}

// ---- RackReferenceCardView -------------------------------------------------

RackReferenceCardView::RackReferenceCardView(ReferenceCardKind kind, const SkinTokens& tokens, QWidget* parent)
	: ReferenceCardView(parent), skinTokens(tokens), unitKind(kind)
{
	QWidget* page = contentWidget();
	QVBoxLayout* pageLayout = new QVBoxLayout(page);
	pageLayout->setContentsMargins(0, 2, 0, 2);
	pageLayout->setSpacing(1);
	rootLayout = new QHBoxLayout();
	rootLayout->setContentsMargins(0, 0, 0, 0);
	rootLayout->setSpacing(10);
	// The row keeps any spare height, as it did before the status line had
	// its own line.
	pageLayout->addLayout(rootLayout, 1);

	// The status lamp leads the face: on hardware the service lamp sits
	// beside the label strip, and state is read from lamps before words.
	lamp = new RackStatusLamp(skinTokens, page);
	rootLayout->addWidget(lamp, 0, Qt::AlignVCenter);

	// The engraved label strip: function caption + stamped tags over the
	// target's name, with the location and any service note as sub-printing.
	labelArea = new QWidget(page);
	labelArea->setObjectName(QStringLiteral("RackRefLabelArea"));
	QVBoxLayout* labelLayout = new QVBoxLayout(labelArea);
	labelLayout->setContentsMargins(0, 0, 0, 0);
	labelLayout->setSpacing(1);

	QWidget* captionRow = new QWidget(labelArea);
	captionRow->setObjectName(QStringLiteral("RackRefCaptionRow"));
	QHBoxLayout* captionLayout = new QHBoxLayout(captionRow);
	captionLayout->setContentsMargins(0, 0, 0, 0);
	captionLayout->setSpacing(6);

	captionLabel = new RackEngravedLabel(skinTokens, captionRow);
	captionLabel->setPixelSize(9);
	captionLabel->setLetterSpacing(2.0);
	captionLabel->setInk(RackEngravedLabel::Ink::Muted);
	captionLabel->setText(captionForKind(kind));
	captionLayout->addWidget(captionLabel, 0, Qt::AlignVCenter);

	// A VST unit says what it is on a readout instead of the engraved
	// caption: the loaded ABI and the service condition burn in segments
	// (display clause), and the unit's name prints right after it, so the
	// lamp, the readout and the name sit on one line. The brass nameplate
	// that used to carry the ABI at the header's right edge is gone (issue
	// #508: the unit said VST three times).
	const bool moduleUnit = kind == ReferenceCardKind::Vst;
	if (moduleUnit)
	{
		moduleReadout = new RackLcdWindow(skinTokens, captionRow);
		captionLayout->addWidget(moduleReadout, 0, Qt::AlignVCenter);
		captionLabel->setVisible(false);
		captionLayout->setSpacing(10);
	}

	// The absolute-path hazard as a stamped wireframe tag in warning ink
	// (untranslated hardware marking).
	absStamp = new RackEngravedLabel(skinTokens, captionRow);
	absStamp->setPixelSize(9);
	absStamp->setLetterSpacing(1.0);
	absStamp->setInk(RackEngravedLabel::Ink::Warning);
	absStamp->setStamped(true);
	absStamp->setText(QStringLiteral("ABS"));
	absStamp->setVisible(false);
	captionLayout->addWidget(absStamp, 0, Qt::AlignVCenter);

	// The service condition caption (NOT FOUND / EMPTY SLOT): one small
	// engraving, never an alarm sentence across the plate.
	serviceTag = new RackEngravedLabel(skinTokens, captionRow);
	serviceTag->setPixelSize(9);
	serviceTag->setLetterSpacing(1.5);
	serviceTag->setInk(RackEngravedLabel::Ink::Warning);
	serviceTag->setVisible(false);
	captionLayout->addWidget(serviceTag, 0, Qt::AlignVCenter);

	captionLayout->addStretch(1);
	labelLayout->addWidget(captionRow);

	nameLabel = new RackEngravedLabel(skinTokens, labelArea);
	nameLabel->setPixelSize(14);
	nameLabel->setLetterSpacing(0.4);
	nameLabel->setElideMode(Qt::ElideMiddle);
	installNameActivation(nameLabel);
	if (moduleUnit)
		captionLayout->insertWidget(captionLayout->indexOf(moduleReadout) + 1, nameLabel, 0, Qt::AlignVCenter);
	else
		labelLayout->addWidget(nameLabel);

	dirLabel = new RackEngravedLabel(skinTokens, labelArea);
	dirLabel->setPixelSize(11);
	dirLabel->setBoldFace(false);
	dirLabel->setInk(RackEngravedLabel::Ink::Muted);
	dirLabel->setElideMode(Qt::ElideMiddle);
	dirLabel->setVisible(false);
	labelLayout->addWidget(dirLabel);

	rootLayout->addWidget(labelArea, 0, Qt::AlignVCenter);

	// The impulse-response readout window sits between the label strip and
	// the machine buttons, where hardware mounts its meters.
	lcdWindow = new RackLcdWindow(skinTokens, page);
	lcdWindow->setVisible(false);
	// An impulse response converted to the device rate prints both rates
	// and the added time, which the card's 320 px cap cut to "48000 ...". The
	// convolution units' display takes the width it needs; only when the
	// plate itself is narrower does it elide, as before.
	if (kind == ReferenceCardKind::Convolution || kind == ReferenceCardKind::MultiConvolution)
		lcdWindow->setMaximumWidth(QWIDGETSIZE_MAX);
	rootLayout->addWidget(lcdWindow, 0, Qt::AlignVCenter);

	// The machine buttons mount right after the readout window, not on the
	// far end of the plate; the empty plate continues to the right.
	actionLayout = new QHBoxLayout();
	actionLayout->setContentsMargins(0, 0, 0, 0);
	actionLayout->setSpacing(4);
	rootLayout->addLayout(actionLayout);
	rootLayout->addStretch(1);
	trailingStretch = rootLayout->itemAt(rootLayout->count() - 1)->spacerItem();

	// The service note is a sentence, not a label: it prints on its own line
	// across the plate under the unit, aligned with the label strip, and
	// wraps rather than elides (the other skins give the card status line
	// the full width too). Squeezed into the label strip it was the first
	// thing the row's width pressure cut, and the VST bus messages never fit.
	QHBoxLayout* statusLayout = new QHBoxLayout();
	statusLayout->setContentsMargins(lamp->width() + rootLayout->spacing(), 0, 0, 0);
	statusLayout->setSpacing(0);
	statusLabel = new RackEngravedLabel(skinTokens, page);
	statusLabel->setPixelSize(11);
	statusLabel->setBoldFace(false);
	statusLabel->setWordWrap(true);
	statusLabel->setVisible(false);
	statusLayout->addWidget(statusLabel, 1);
	pageLayout->addLayout(statusLayout);
}

void RackReferenceCardView::placeActionButton(ActionRole role, QAbstractButton* button)
{
	button->setParent(contentWidget());
	Q_UNUSED(role);
	// Host order is display order; the caps mount centered on the plate.
	actionLayout->addWidget(button, 0, Qt::AlignVCenter);
}

void RackReferenceCardView::placeBusStrip(QWidget* strip)
{
	// Where hardware mounts its meters: between the engraved label strip and
	// the machine buttons, the same seat the LCD readout takes on IR units.
	// The strip paints its own recessed sub-panel.
	strip->setParent(contentWidget());
	busStrip = strip;
	if (rowMode && wiringLayout != nullptr)
	{
		wiringLayout->insertWidget(wiringLayout->indexOf(dirLabel) + 1, strip, 0, Qt::AlignVCenter);
		strip->installEventFilter(this);
		updateRowArrangement();
		return;
	}
	rootLayout->insertWidget(rootLayout->indexOf(lcdWindow), strip, 0, Qt::AlignVCenter);
}

void RackReferenceCardView::setInlineRow(bool inlineRow)
{
	if (!inlineRow || rowMode)
		return;
	const bool profileUnit = unitKind == ReferenceCardKind::Subwoofer;
	if (moduleReadout == nullptr && !profileUnit)
	{
		// Convolution and MultiConvolution keep the card's one line, which
		// fits the 960 px row; the display clause still holds there: the
		// readout shows its whole text and the name gives way, down to 12
		// characters. Include carries no readout and keeps its face.
		if (unitKind != ReferenceCardKind::Include)
		{
			lcdWindow->setWholeText(true);
			nameLabel->setMinimumCharacters(12);
		}
		return;
	}
	rowMode = true;

	// A row has the plate's width but not a card's: lamp, readout, name, bus
	// strip and caps on one line overflowed the 960 px row (the Auto state
	// scrolled sideways) or cut the readout and the name. So the row says the
	// unit in two lines: line 1 is identity and actions, line 2 is where the
	// unit points (the path) and how it is wired (the bus strip). The
	// Subwoofer Routing unit's readout (layout, crossover, LFE, trim) did not
	// fit beside its name and caps either (cut to "TRIM -14..."), so it
	// moves to line 2 after the path the same way.
	QVBoxLayout* pageLayout = qobject_cast<QVBoxLayout*>(contentWidget()->layout());
	if (pageLayout == nullptr)
		return;
	wiringLayout = new QHBoxLayout();
	// Aligned with the label strip, like the status line under it.
	wiringLayout->setContentsMargins(lamp->width() + rootLayout->spacing(), 0, 0, 0);
	wiringLayout->setSpacing(rootLayout->spacing());
	pageLayout->insertLayout(pageLayout->indexOf(rootLayout) + 1, wiringLayout);

	// The Subwoofer Routing unit's path joins line 2 only while the readout
	// is there (updateRowArrangement): a profile that is not found keeps the
	// card's one line, its folder under the name.
	if (!profileUnit)
	{
		if (QLayout* labelLayout = labelArea->layout())
			labelLayout->removeWidget(dirLabel);
		wiringLayout->addWidget(dirLabel, 0, Qt::AlignVCenter);
	}
	if (busStrip != nullptr)
	{
		rootLayout->removeWidget(busStrip);
		wiringLayout->addWidget(busStrip, 0, Qt::AlignVCenter);
	}
	if (profileUnit)
	{
		rootLayout->removeWidget(lcdWindow);
		wiringLayout->addWidget(lcdWindow, 0, Qt::AlignVCenter);
	}
	// The path takes what the bus strip or the readout leaves and elides
	// first; a QBoxLayout skips this spacer while everything else on the
	// line is hidden, so an empty line 2 takes no height.
	wiringLayout->addStretch(1);

	// The display clause: a readout shows its whole text or is not there.
	// The name keeps 12 characters before it elides.
	if (moduleReadout != nullptr)
		moduleReadout->setWholeText(true);
	lcdWindow->setWholeText(true);
	nameLabel->setMinimumCharacters(12);

	// Line 2's parts are shown and hidden by the host (the bus strip by the
	// VST editor, the path and the readout by applyState), so the
	// arrangement follows their visibility rather than one moment's answer.
	dirLabel->installEventFilter(this);
	if (busStrip != nullptr)
		busStrip->installEventFilter(this);
	if (profileUnit)
		lcdWindow->installEventFilter(this);
	updateRowArrangement();
}

bool RackReferenceCardView::eventFilter(QObject* watched, QEvent* event)
{
	if (rowMode && (watched == dirLabel || watched == busStrip || watched == lcdWindow)
		&& (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent))
		updateRowArrangement();
	return ReferenceCardView::eventFilter(watched, event);
}

void RackReferenceCardView::updateRowArrangement()
{
	// Moving the path between the lines reparents it, and the hide and show
	// that come with the reparenting land back here through eventFilter.
	if (!rowMode || trailingStretch == nullptr || wiringLayout == nullptr || arranging)
		return;
	arranging = true;
	bool secondLine = !dirLabel->isHidden() || (busStrip != nullptr && !busStrip->isHidden());
	if (wiringLayout->indexOf(lcdWindow) >= 0)
	{
		// The Subwoofer Routing unit: line 2 is the path and the readout
		// while the readout prints (a loaded profile). Without it (a profile
		// that is not found or cannot be read) the path goes back under the
		// name and the unit keeps the card's single line.
		const bool readoutShown = !lcdWindow->isHidden();
		QBoxLayout* labelLayout = qobject_cast<QBoxLayout*>(labelArea->layout());
		if (readoutShown && wiringLayout->indexOf(dirLabel) < 0)
		{
			if (labelLayout != nullptr)
				labelLayout->removeWidget(dirLabel);
			wiringLayout->insertWidget(0, dirLabel, 0, Qt::AlignVCenter);
		}
		else if (!readoutShown && labelLayout != nullptr && labelLayout->indexOf(dirLabel) < 0)
		{
			wiringLayout->removeWidget(dirLabel);
			labelLayout->addWidget(dirLabel);
		}
		secondLine = readoutShown;
	}
	// With a second line the caps sit at the right end of line 1 and the
	// label strip (the name) takes the stretch. Without one (a module that
	// is not found and shows no bus strip, a routing profile that is not
	// found and has no readout) the unit is the card's single line, caps
	// packed after the name, exactly as the approved row drew it.
	const int stretchIndex = rootLayout->indexOf(trailingStretch);
	if (secondLine)
	{
		trailingStretch->changeSize(0, 0, QSizePolicy::Fixed, QSizePolicy::Minimum);
		rootLayout->setStretch(stretchIndex, 0);
		rootLayout->setStretchFactor(labelArea, 1);
	}
	else
	{
		trailingStretch->changeSize(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum);
		rootLayout->setStretch(stretchIndex, 1);
		rootLayout->setStretchFactor(labelArea, 0);
	}
	rootLayout->invalidate();
	arranging = false;
}

void RackReferenceCardView::addLeadingWidget(QWidget* widget)
{
	widget->setParent(contentWidget());
	// Between the lamp and the label strip: the output selector is part of
	// the reference grammar ("<channel> <file>") and reads as a panel
	// selector ahead of the engraved label (QSS dresses it as the R2
	// engraved-selector treatment).
	rootLayout->insertWidget(1, widget, 0, Qt::AlignVCenter);
}

void RackReferenceCardView::applyState(const ReferenceCardState& state)
{
	const bool emptyRef = state.editText.trimmed().isEmpty();

	nameLabel->setText(state.name);
	nameLabel->setDimmed(state.missing);
	// While the unit is still being checked the name prints in the plate's
	// muted sub-printing ink: not the receded missing name, not yet the
	// confirmed body ink.
	nameLabel->setInk(state.checking ? RackEngravedLabel::Ink::Muted : RackEngravedLabel::Ink::Body);
	nameLabel->setHotTrack(state.nameClickable && !state.missing && !state.checking);
	nameLabel->setToolTip(state.fullPath);

	absStamp->setVisible(state.absolutePath && !state.missing && !state.checking);

	// The service condition: a broken reference engraves NOT FOUND; a
	// reference that was never set reads as a pulled module's empty slot.
	// While the file is still being looked for (audit #467 TD-59) the same
	// slot carries CHECKING in the muted faceplate ink - hardware printing,
	// untranslated like NOT FOUND (rack.md rule 8), and amber stays with the
	// lamps.
	if (state.missing)
	{
		serviceTag->setText(emptyRef ? QStringLiteral("EMPTY SLOT") : QStringLiteral("NOT FOUND"));
		serviceTag->setInk(emptyRef ? RackEngravedLabel::Ink::Muted : RackEngravedLabel::Ink::Warning);
	}
	else if (state.checking)
	{
		serviceTag->setText(QStringLiteral("CHECKING"));
		serviceTag->setInk(RackEngravedLabel::Ink::Muted);
	}
	serviceTag->setVisible(state.missing || state.checking);
	if (moduleReadout != nullptr)
	{
		// One readout says both facts, so the engraved service tag stays
		// dark on this unit. Before a module loads the ABI is not known and
		// the readout prints the family name.
		QString segments = (state.formatBadge.isEmpty() ? QStringLiteral("VST") : state.formatBadge)
			+ QStringLiteral(" MODULE");
		if (state.missing)
			segments = emptyRef ? QStringLiteral("EMPTY SLOT") : segments + QStringLiteral("  NOT FOUND");
		else if (state.checking)
			segments += QStringLiteral("  CHECKING");
		moduleReadout->setSegments(segments);
		serviceTag->setVisible(false);
	}

	// Sub-printed as the containing prefix ("Surround\"): the folder holds
	// the unit's program, so it engraves as a path prefix, not as a sub-item
	// of the name above.
	dirLabel->setText(state.locationPrefix());
	dirLabel->setToolTip(state.directory);
	dirLabel->setVisible(!state.directory.isEmpty());

	statusLabel->setText(state.statusText);
	statusLabel->setToolTip(state.statusText);
	statusLabel->setInk(state.statusSeverity == ReferenceCardState::Severity::Critical
		? RackEngravedLabel::Ink::Danger
		: state.statusSeverity == ReferenceCardState::Severity::Warning
		? RackEngravedLabel::Ink::Warning
		: RackEngravedLabel::Ink::Muted);
	statusLabel->setVisible(!state.statusText.isEmpty());

	lcdWindow->setSegments(state.readout.join(QStringLiteral("  ")));
	lcdWindow->setVisible(!state.readout.isEmpty());

	// The lamp reads the reference's health: green = resolved, amber =
	// service warning, red = broken/unreadable, dark dome = empty slot or a
	// unit still being checked (no lamp claims what is not known yet).
	const SkinTokens& tokens = skinTokens;
	QColor lampColor(tokens.accent2);
	bool lampLit = true;
	if (state.checking)
	{
		lampLit = false;
	}
	else if (state.missing)
	{
		if (emptyRef)
			lampLit = false;
		else
			lampColor = QColor(tokens.danger);
	}
	else if (state.statusSeverity == ReferenceCardState::Severity::Critical)
	{
		lampColor = QColor(tokens.danger);
	}
	else if (state.statusSeverity == ReferenceCardState::Severity::Warning)
	{
		// A lamp, not ink: it keeps the lit amber on both finishes while the
		// light finish's warning token is a dark printing ink.
		lampColor = QColor(0xF5, 0x9E, 0x0B);
	}
	lamp->setLamp(lampColor, lampLit);

	// While the reference is broken, the Browse cap carries the engraved
	// LOCATE service lettering (hardware printing, untranslated; the host's
	// translated tooltip stays). Healthy caps go back to the icon.
	if (QAbstractButton* browse = actionButton(ActionRole::Browse))
	{
		const bool locate = locateMode();
		browse->setText(locate ? QStringLiteral("LOCATE") : QString());
		if (QToolButton* toolButton = qobject_cast<QToolButton*>(browse))
			toolButton->setToolButtonStyle(locate ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
		if (browse->property("rackLocate").toBool() != locate)
		{
			browse->setProperty("rackLocate", locate);
			repolish(browse);
		}
	}
}
