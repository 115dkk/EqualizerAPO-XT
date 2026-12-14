/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Neutral default implementations of the ISkin hooks, shared by every
	skin that does not override them. The hooks every skin must answer are
	pure virtual; their neutral rendering lives in HeritageSkin.cpp.
*/

#include "ISkin.h"

#include <QAction>
#include <QFileDialog>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QPainterStateGuard>
#include <QToolBar>
#include <QToolButton>
#include <QtMath>

#include "Editor/helpers/GUIHelper.h"
#include "Editor/widgets/FilterPickerView.h"
#include "Editor/widgets/cards/DefaultReferenceCardView.h"
#include "Editor/widgets/cards/VSTSlotFillRail.h"
#include "shared/SkinPaint.h"
#include "SkinThemeData.h"

namespace
{
// Point on the largest circle inscribed in rect; the shared skinArcPoint owns
// the screen-Y trig (Qt angles run counter-clockwise from 3 o'clock).
QPointF pointOnArc(const QRectF& rect, double degrees)
{
	return skinArcPoint(rect.center(), qMin(rect.width(), rect.height()) / 2.0, degrees);
}
}

SkinTokens ISkin::tokens(bool dark) const
{
	return SkinThemeData::tokens(id(), dark);
}

KnobGesture ISkin::knobGesture() const
{
	return KnobGesture::Rotary;
}

void ISkin::paintKnob(QPainter& painter, const QRect& rect, const KnobState& state, const SkinTokens& tokens) const
{
	painter.setRenderHint(QPainter::Antialiasing);

	// Draw inside a centred square so the knob stays circular even when the
	// hosting widget is not square (promoted legacy dials are 100x66).
	QRectF inner = QRectF(rect).adjusted(9, 9, -9, -9);
	double side = qMin(inner.width(), inner.height());
	QRectF knobRect(inner.center().x() - side / 2.0, inner.center().y() - side / 2.0, side, side);
	int spanDegrees = 270;
	int startDegrees = 135;
	double ratio = state.ratio;

	QPen trackPen(QColor(tokens.border), 6, Qt::SolidLine, Qt::RoundCap);
	painter.setPen(trackPen);
	painter.drawArc(knobRect, -startDegrees * 16, -spanDegrees * 16);

	QPen valuePen(QColor(tokens.accent), 6, Qt::SolidLine, Qt::RoundCap);
	painter.setPen(valuePen);
	painter.drawArc(knobRect, -startDegrees * 16, -static_cast<int>(spanDegrees * ratio * 16));

	QColor fill(tokens.card);
	painter.setPen(QPen(QColor(tokens.border), 1));
	painter.setBrush(fill);
	painter.drawEllipse(knobRect.adjusted(6, 6, -6, -6));

	double endDegrees = startDegrees + spanDegrees * ratio;
	QPointF dot = pointOnArc(knobRect.adjusted(3, 3, -3, -3), -endDegrees);
	painter.setPen(Qt::NoPen);
	painter.setBrush(QColor(tokens.accent));
	painter.drawEllipse(dot, 4, 4);

	// Only draw centred text when an explicit value string was supplied (e.g.
	// the Preamp card). Promoted legacy dials drive a separate spin box for the
	// real value and map the dial to log-scaled steps, so painting value() here
	// would show a meaningless step count.
	if (!state.valueText.isEmpty())
	{
		painter.setPen(QColor(tokens.text));
		QFont valueFont = painter.font();
		valueFont.setBold(true);
		valueFont.setPointSizeF(qMax(7.0, valueFont.pointSizeF() - 1.0));
		painter.setFont(valueFont);
		painter.drawText(rect, Qt::AlignCenter, state.valueText);
	}
}

int ISkin::knobInkHeight(const QSize& box, const SkinTokens& tokens) const
{
	static QHash<QString, int> measured;
	const QString key = QStringLiteral("%1/%2/%3x%4").arg(id()).arg(tokens.dark ? 1 : 0).arg(box.width()).arg(box.height());
	const auto found = measured.constFind(key);
	if (found != measured.constEnd())
		return found.value();
	// Painted at four times the box, so an antialiased edge counts as ink.
	constexpr int scale = 4;
	QImage image(box * scale, QImage::Format_ARGB32_Premultiplied);
	image.setDevicePixelRatio(scale);
	image.fill(Qt::transparent);
	{
		QPainter painter(&image);
		const QRect rect(QPoint(0, 0), box);
		for (const bool bipolar : { false, true })
		{
			for (const bool withText : { false, true })
			{
				for (int look = 0; look < 5; ++look)
				{
					for (const int value : { 0, 50, 100 })
					{
						KnobState state;
						state.minimum = 0;
						state.maximum = 100;
						state.value = value;
						state.ratio = value / 100.0;
						state.bipolar = bipolar;
						state.valueText = withText ? QStringLiteral("-12.0 dB") : QString();
						state.enabled = look != 4;
						state.hovered = look == 1;
						state.focused = look == 2;
						state.dragging = look == 3;
						const QPainterStateGuard guard(&painter);
						paintKnob(painter, rect, state, tokens);
					}
				}
			}
		}
	}
	int lowest = -1;
	for (int y = image.height() - 1; y >= 0 && lowest < 0; --y)
	{
		const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
		for (int x = 0; x < image.width(); ++x)
		{
			if (qAlpha(line[x]) != 0)
			{
				lowest = y;
				break;
			}
		}
	}
	const int height = lowest < 0 ? 0 : qMin(box.height(), (lowest + scale) / scale);
	measured.insert(key, height);
	return height;
}

bool ISkin::paintChannelBadge(QPainter& painter, const QRect& rect, const QString& channel,
	bool virtualChannel, const SkinTokens& tokens) const
{
	Q_UNUSED(painter);
	Q_UNUSED(rect);
	Q_UNUSED(channel);
	Q_UNUSED(virtualChannel);
	Q_UNUSED(tokens);
	return false;
}

QIcon ISkin::powerToggleIcon(bool enabled, const SkinTokens& tokens) const
{
	// Dark boards keep the shared glyphs: the white "on" disc reads on every
	// dark skin's switched-on cap. On a light board that disc sits on a pale
	// cap and printed fainter than the black "off" one, so a running line
	// looked like the switched-off one. Once the power switch became the one
	// capped control on a card head (#456), that inversion was the first
	// thing it said. Light boards ink it like the matrix board does: body ink
	// on, muted off.
	if (tokens.dark)
		return QIcon();
	return GUIHelper::tintedIcon(
		enabled ? QStringLiteral(":/icons/power_on.svg") : QStringLiteral(":/icons/power_off.svg"),
		QColor(enabled ? tokens.text : tokens.mutedText), 16);
}

// Outline-style skins ink the badge in the type colour, filled-style skins
// use the type colour as the pill background.
BadgeTreatment ISkin::badgeTreatment(const CommandRowInfo& info, const QString& typeColor,
	const QString& badgeToken, const SkinTokens& tokens) const
{
	Q_UNUSED(info);
	Q_UNUSED(badgeToken);
	const bool outlineBadge = tokens.badgeStyle == SkinTokens::OutlineOnly || tokens.badgeStyle == SkinTokens::WireframeBorder;
	return {
		QStringLiteral("color:%1; border-color:%2; background-color:%3;")
			.arg(outlineBadge ? typeColor : QStringLiteral("white"),
				typeColor,
				outlineBadge ? QStringLiteral("transparent") : typeColor),
		outlineBadge ? QColor(typeColor) : QColor(Qt::white)
	};
}

void ISkin::prepareCommandRow(const CommandRowInfo&, QWidget*, QWidget*, QWidget*, const SkinTokens&) const
{
	// Neutral default: rows keep their stock construction.
}

bool ISkin::supportsRowMode() const
{
	// Neutral default: the list stays in cards.
	return false;
}

void ISkin::paintCardChrome(QPainter&, const QRect&, const CommandRowInfo&, const SkinTokens&) const
{
	// Neutral default: no painted decoration on top of the QSS chrome.
}

bool ISkin::paintScopeGutter(QPainter&, const QSize&, const CommandRowInfo&, const SkinTokens&) const
{
	// Neutral default: the shared channel-rail painting stays in charge.
	return false;
}

bool ISkin::logicSiblingsIndentAsMembers() const
{
	// Default: ElseIf/Else/EndIf indent with the block members, so a scope
	// lane in the gutter passes them (Rack, Studio, Matrix, Flat). Minimal
	// and Heritage answer false.
	return true;
}

bool ISkin::showsUnusableVstBusStrip() const
{
	return true;
}

QString ISkin::fieldCaption(const FieldCaptionText& text) const
{
	return text.caption;
}

void ISkin::paintAnalysisGraph(QPainter& painter, const AnalysisGraphState& state, const SkinTokens& tokens) const
{
	// Neutral default: a rounded token ground, the token grid, an accent
	// zero line and an accent response trace over a translucent fill. Also
	// the heritage look.
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setRenderHint(QPainter::TextAntialiasing, true);

	const QColor accent(tokens.accent);
	const QColor muted(tokens.mutedText);
	const bool dark = tokens.dark;

	// The picture comes in two parts (AnalysisGraphState::Layer). Everything up
	// to the axis captions rests; the cursor follows the pointer and is drawn
	// last, inside the clip both parts set. The label font is derived before
	// any part changes the painter's font, so both parts get the same one.
	const bool resting = state.paintsResting();
	QFont labelFont = painter.font();
	labelFont.setPointSizeF(qMax(7.0, labelFont.pointSizeF() - 1.0));

	QRectF bgRect = QRectF(state.rect).adjusted(0.5, 0.5, -0.5, -0.5);
	const qreal radius = qMax(0, tokens.borderRadius - 2);
	QPainterPath bgPath;
	bgPath.addRoundedRect(bgRect, radius, radius);
	if (resting)
	{
		painter.fillPath(bgPath, QColor(tokens.graph));
		painter.setPen(QPen(QColor(tokens.border), 1));
		painter.drawPath(bgPath);
	}
	painter.setClipPath(bgPath);

	if (resting)
	{
		QPen gridPen(QColor(tokens.graphGridMinor.isEmpty() ? tokens.border : tokens.graphGridMinor), 1);
		gridPen.setCosmetic(true);
		painter.setPen(gridPen);
		for (const AnalysisGraphState::GridLine& line : state.vertical)
			painter.drawLine(QPointF(line.pos, state.plotRect.top()), QPointF(line.pos, state.plotRect.bottom()));
		for (const AnalysisGraphState::GridLine& line : state.horizontal)
			painter.drawLine(QPointF(state.plotRect.left(), line.pos), QPointF(state.plotRect.right(), line.pos));

		if (state.zeroVisible)
		{
			QPen zeroPen(accent, 1.4);
			zeroPen.setCosmetic(true);
			painter.setPen(zeroPen);
			painter.drawLine(QPointF(state.plotRect.left(), state.zeroY), QPointF(state.plotRect.right(), state.zeroY));
		}

		for (const QPolygonF& segment : state.curves)
		{
			if (segment.size() < 2)
				continue;
			QPainterPath curvePath;
			curvePath.addPolygon(segment);
			// Closed on the segment's own ends, not the plot's: with more than one
			// segment, sweeping to the plot edges would wash the accent under the
			// gap where the metric had no reading. A single full-width segment ends
			// exactly at the plot edges, so the resting magnitude view is unchanged.
			QPainterPath fillPath = curvePath;
			fillPath.lineTo(segment.last().x(), state.zeroY);
			fillPath.lineTo(segment.first().x(), state.zeroY);
			fillPath.closeSubpath();
			painter.fillPath(fillPath, withAlpha(accent, dark ? 30 : 18));

			QPen curvePen(accent, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
			curvePen.setCosmetic(true);
			painter.setPen(curvePen);
			painter.drawPath(curvePath);
		}

		painter.setFont(labelFont);
		painter.setPen(muted);
		const QRectF footer(state.plotRect.left(), state.plotRect.bottom() + 3, state.plotRect.width(), 18);
		painter.drawText(footer, Qt::AlignLeft | Qt::AlignVCenter, state.leftFooterText);
		painter.drawText(footer, Qt::AlignCenter, state.channelText);
		painter.drawText(footer, Qt::AlignRight | Qt::AlignVCenter, state.rightFooterText);
		painter.drawText(QRectF(state.plotRect.left() + 4, state.plotRect.top() + 3, 70, 18),
			Qt::AlignLeft | Qt::AlignVCenter, state.topValueText);
		painter.drawText(QRectF(state.plotRect.left() + 4, state.plotRect.bottom() - 21, 70, 18),
			Qt::AlignLeft | Qt::AlignVCenter, state.bottomValueText);
	}

	if (state.paintsPointer() && state.cursorValid)
	{
		painter.setFont(labelFont);
		QPen cursorPen(withAlpha(muted, 160), 1, Qt::DashLine);
		cursorPen.setCosmetic(true);
		painter.setPen(cursorPen);
		painter.drawLine(QPointF(state.cursor.x(), state.plotRect.top()), QPointF(state.cursor.x(), state.plotRect.bottom()));
		painter.setPen(QPen(accent, 1.4));
		painter.setBrush(QColor(tokens.card));
		painter.drawEllipse(QPointF(state.cursor.x(), state.curveYAtCursor), 3.5, 3.5);
		if (!state.cursorText.isEmpty())
		{
			painter.setPen(QColor(tokens.text));
			painter.drawText(QRectF(state.plotRect.adjusted(0, 2, -6, 0)), Qt::AlignRight | Qt::AlignTop, state.cursorText);
		}
	}
}

Qt::Orientation ISkin::segmentedControlAxis(int optionCount) const
{
	Q_UNUSED(optionCount);
	return Qt::Horizontal;
}

QSize ISkin::segmentedControlSizeHint(const QStringList& labels, const QFont& font) const
{
	Q_UNUSED(labels);
	Q_UNUSED(font);
	return QSize();
}

void ISkin::paintSegmentedControl(QPainter& painter, const SegmentedControlState& state, const SkinTokens& tokens) const
{
	// Neutral default: a token-coloured pill, the chosen cell filled in accent,
	// the rest reading as muted text on the surface. Also the heritage look.
	if (state.labels.isEmpty())
		return;

	QPainterStateGuard painterState(&painter);
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setRenderHint(QPainter::TextAntialiasing, true);

	const QRectF frame = QRectF(state.rect).adjusted(0.5, 0.5, -0.5, -0.5);
	const qreal radius = qMin(frame.height() / 2.0, qreal(qMax(2, tokens.borderRadius)));
	QPainterPath pill;
	pill.addRoundedRect(frame, radius, radius);
	painter.fillPath(pill, QColor(tokens.surface));
	// The pill's border stays the border under keyboard focus: a recoloured
	// frame round every choice is a frame around the group. Focus shows on
	// the chosen mark below (docs/skins/README.md, shared article 8).
	painter.setPen(QPen(QColor(tokens.border), 1));
	painter.setBrush(Qt::NoBrush);
	painter.drawPath(pill);

	// Drawn at the animated position, so a run through three choices reads as
	// one travelling mark. The inner radius is the outer minus the inset, which
	// is what keeps the two roundings concentric.
	const double inset = 2.0;
	QRectF indicator = state.segmentRect(state.selectionPosition).adjusted(inset, inset, -inset, -inset);
	if (state.enabled)
	{
		QPainterPath mark;
		const qreal innerRadius = qMax(0.0, radius - inset);
		mark.addRoundedRect(indicator, innerRadius, innerRadius);
		painter.fillPath(mark, withAlpha(QColor(tokens.accent), state.pressedIndex == state.selectedIndex ? 220 : 255));
		if (state.focused)
		{
			// One line on the mark's own outline. The mark is filled with the
			// accent, which the focus colour may equal, so the line is taken
			// toward the body ink to stay visible against its own fill.
			painter.setPen(QPen(mixColor(QColor(tokens.focusRing), QColor(tokens.text), 0.35), 1));
			painter.setBrush(Qt::NoBrush);
			painter.drawPath(mark);
		}
	}

	for (int i = 0; i < state.labels.size(); i++)
	{
		const QRectF cell = state.segmentRect(i);
		QColor ink(i == state.selectedIndex ? tokens.cardSelected : tokens.mutedText);
		if (i == state.selectedIndex)
			ink = QColor(tokens.surface);
		if (!state.enabled)
			ink = withAlpha(QColor(tokens.mutedText), 110);
		else if (i != state.selectedIndex && i == state.hoveredIndex)
			ink = QColor(tokens.text);
		painter.setPen(ink);
		painter.drawText(cell, Qt::AlignCenter, state.labels.at(i));
	}
}

QSize ISkin::vstSlotFillCellSize(const QString& role, const QString& value, const SkinTokens& tokens) const
{
	// The font sizes of Studio's cell and of the neutral cell
	// (HeritageSkin::paintVstSlotFillCell), with the caret reserved
	// separately. Only those painters are measured here: every product skin
	// whose cell fonts or paddings differ answers this hook itself.
	QFont roleFont(tokens.fontFamily);
	roleFont.setPixelSize(10);
	QFont valueFont(tokens.monoFontFamily);
	valueFont.setPixelSize(12);
	return QSize(qRound(6 * 2
		+ QFontMetricsF(roleFont).horizontalAdvance(role) + 5
		+ QFontMetricsF(valueFont).horizontalAdvance(value) + 4
		+ 6), VSTSlotFillRail::cellHeight());
}

void ISkin::paintVstSlotFillRail(QPainter& painter, const VstSlotFillRailState& state, const SkinTokens& tokens) const
{
	// Neutral default (moved here from HeritageSkin once every product skin
	// answered the joined block): a quiet sunken tray under the cells, and the fold
	// latch as a small labelled toggle - a state dot plus the FILL token -
	// so the whole-feature fold never reads as one more channel dropdown.
	QPainterStateGuard painterState(&painter);
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setRenderHint(QPainter::TextAntialiasing, true);

	if (!state.cellsRect.isNull() && !state.collapsed)
	{
		const QRectF tray = QRectF(state.cellsRect).adjusted(-4, -3,
			4, 3);
		painter.setPen(QPen(withAlpha(QColor(tokens.border), 120), 1));
		painter.setBrush(withAlpha(QColor(tokens.surfaceSunken), 90));
		painter.drawRoundedRect(tray, 4, 4);
	}

	if (state.latchRect.isNull())
		return;

	const QRectF latch = QRectF(state.latchRect).adjusted(0.5, 0.5, -0.5, -0.5);
	QColor latchBorder(state.latchFocused ? tokens.focusRing : tokens.border);
	if (state.latchHovered && !state.latchFocused)
		latchBorder = QColor(tokens.mutedText);
	painter.setPen(QPen(latchBorder, 1));
	painter.setBrush(QColor(state.latchPressed ? tokens.cardHover : tokens.surface));
	painter.drawRoundedRect(latch, latch.height() / 2.0, latch.height() / 2.0);

	const qreal dotRadius = 3;
	const QColor dot = state.collapsed ? QColor(tokens.mutedText) : QColor(tokens.accent);
	painter.setPen(Qt::NoPen);
	painter.setBrush(state.enabled ? dot : withAlpha(dot, 140));
	painter.drawEllipse(QPointF(latch.left() + 9, latch.center().y() + 0.5),
		dotRadius, dotRadius);

	QFont latchFont = painter.font();
	latchFont.setPixelSize(10);
	painter.setFont(latchFont);
	painter.setPen(QColor(state.collapsed ? tokens.mutedText : tokens.text));
	QRectF labelRect = latch;
	labelRect.setLeft(latch.left() + 15);
	painter.drawText(labelRect, Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("FILL"));
}

VstSlotFillArrangement ISkin::vstSlotFillArrangement() const
{
	return VstSlotFillArrangement::SplitRails;
}

namespace
{
// The neutral block's faces: the role, captions and latch legend in a 10px
// body face, the channel in the 12px mono face of the neutral cell.
QFont neutralFillLabelFont(const SkinTokens& tokens)
{
	QFont font(tokens.fontFamily);
	font.setPixelSize(10);
	return font;
}
}

VstSlotFillBlockMetrics ISkin::vstSlotFillBlockMetrics(bool collapsed, const SkinTokens& tokens) const
{
	Q_UNUSED(collapsed);
	const QFontMetricsF label(neutralFillLabelFont(tokens));
	VstSlotFillBlockMetrics metrics;
	metrics.captionWidth = qCeil(qMax(label.horizontalAdvance(QStringLiteral("IN")),
		label.horizontalAdvance(QStringLiteral("OUT"))));
	metrics.latchWidth = qCeil(14.0 + label.horizontalAdvance(QStringLiteral("FILL")) + 6.0);
	metrics.latchHeight = metrics.cellHeight;
	return metrics;
}

int ISkin::vstSlotFillBlockColumnWidth(const QString& role, const QString& value, bool output,
	const SkinTokens& tokens) const
{
	Q_UNUSED(output);
	QFont valueFont(tokens.monoFontFamily);
	valueFont.setPixelSize(12);
	const qreal roleWidth = QFontMetricsF(neutralFillLabelFont(tokens)).horizontalAdvance(role);
	const qreal valueWidth = QFontMetricsF(valueFont).horizontalAdvance(value);
	return qCeil(qMax(roleWidth + 2.0, 6.0 + valueWidth + 4.0 + 6.0 + 6.0));
}

void ISkin::paintVstSlotFillBlock(QPainter& painter, const VstSlotFillBlockState& state, const SkinTokens& tokens) const
{
	QPainterStateGuard guard(&painter);
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setRenderHint(QPainter::TextAntialiasing, true);
	const QColor muted = withAlpha(QColor(tokens.mutedText), state.enabled ? 255 : 150);
	painter.setFont(neutralFillLabelFont(tokens));
	painter.setPen(muted);
	for (const VstSlotFillBlockState::Caption& caption : state.captions)
		painter.drawText(caption.rect, Qt::AlignRight | Qt::AlignVCenter,
			caption.output ? QStringLiteral("OUT") : QStringLiteral("IN"));
	for (const VstSlotFillBlockState::Role& role : state.roles)
		painter.drawText(role.rect, Qt::AlignHCenter | Qt::AlignVCenter, role.role);
	if (state.latchRect.isNull() || !state.latchActive)
		return;
	const QRectF latch = QRectF(state.latchRect).adjusted(0.5, 0.5, -0.5, -0.5);
	painter.setPen(QPen(state.latchFocused ? QColor(tokens.accent) : QColor(tokens.border), 1));
	painter.setBrush(state.latchHovered || state.latchPressed ? QColor(tokens.cardHover) : Qt::NoBrush);
	painter.drawRoundedRect(latch, 3.0, 3.0);
	painter.setPen(Qt::NoPen);
	painter.setBrush(state.collapsed ? muted : QColor(tokens.accent));
	painter.drawEllipse(QPointF(latch.left() + 7.0, latch.center().y()), 2.5, 2.5);
	painter.setPen(state.collapsed ? muted : QColor(tokens.text));
	painter.drawText(latch.adjusted(14.0, 0.0, -2.0, 0.0), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("FILL"));
}

FilterPickerView* ISkin::createFilterPicker(QWidget* parent, const SkinTokens& tokens) const
{
	// Neutral default: the shared search-over-sections dropdown, styled by
	// QSS rather than tokens.
	Q_UNUSED(tokens);
	return new DefaultFilterPickerView(parent);
}

ReferenceCardView* ISkin::createReferenceCardView(ReferenceCardKind kind, QWidget* parent,
	const SkinTokens& tokens) const
{
	// Neutral default: the plain token-styled information hierarchy. kind is
	// unused here because the neutral view derives everything from the state;
	// skins that split their answer per kind branch on it.
	Q_UNUSED(kind);
	return new DefaultReferenceCardView(tokens, parent);
}

void ISkin::paintTitleBarChrome(QPainter&, const QRect&, const SkinTokens&) const
{
	// Neutral default: the QSS background is the whole story.
}

void ISkin::styleMainToolbar(QToolBar* toolBar, const SkinTokens& tokens) const
{
	if (toolBar == nullptr)
		return;

	// Neutral default: the shared modern stroke icons, tinted with the text
	// token so they follow every skin's dark/light ink. This replaces the
	// legacy .ico set the .ui file still references (kept there so a skin
	// could deliberately return to it).
	const QColor ink(tokens.text);
	toolBar->setIconSize(QSize(18, 18));
	for (QAction* action : toolBar->actions())
	{
		if (action->objectName() == QStringLiteral("actionNew"))
			action->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/file-new.svg"), ink, 18));
		else if (action->objectName() == QStringLiteral("actionOpen"))
			action->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/folder-open.svg"), ink, 18));
		else if (action->objectName() == QStringLiteral("actionSave"))
			action->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/save.svg"), ink, 18));
		else if (action->objectName() == QStringLiteral("actionUndo"))
			action->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/undo.svg"), ink, 18));
		else if (action->objectName() == QStringLiteral("actionRedo"))
			action->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/redo.svg"), ink, 18));
	}
}

void ISkin::styleFileDialog(QFileDialog* dialog, const SkinTokens& tokens) const
{
	if (dialog == nullptr)
		return;

	// Neutral default: the shared modern stroke set on the dialog's own
	// navigation buttons, tinted with the text token. QFileDialog seeds these
	// from QStyle::standardIcon, which is the last place the platform style's
	// 2005-era pictograms would survive inside a skinned session.
	const QColor ink(tokens.text);
	for (const SkinFileDialogNavButton& button : fileDialogNavButtons())
	{
		QToolButton* toolButton = dialog->findChild<QToolButton*>(QLatin1String(button.name));
		if (toolButton != nullptr)
		{
			toolButton->setIcon(GUIHelper::tintedIcon(QLatin1String(button.resource), ink, 18));
			toolButton->setIconSize(QSize(18, 18));
		}
	}
}

PhoneControlMetrics ISkin::phoneControlMetrics(const PhoneControlProbe& probe, const SkinTokens& tokens) const
{
	Q_UNUSED(tokens);
	PhoneControlMetrics metrics;
	metrics.slim = true;
	metrics.control = probe.textHeight + 4;
	metrics.powerWidth = probe.powerHeight > 0
		? (probe.powerWidth * metrics.control + probe.powerHeight / 2) / probe.powerHeight
		: metrics.control;
	metrics.powerPill = probe.powerPill;
	return metrics;
}

void ISkin::paintSpatialField(QPainter& painter, const SpatialFieldState& state, const SkinTokens& tokens) const
{
	// Neutral default, also the heritage look: a token ground, the listening
	// circle, the speakers as small squares that fill with their bed's
	// level, and the moving objects as dots whose size is their level. An
	// object above or below ear level carries a ring that grows with height.
	painter.setRenderHint(QPainter::Antialiasing, true);
	const QColor ink(tokens.text);
	const QColor muted(tokens.mutedText);
	const QColor line(tokens.border);

	const QRectF frame = QRectF(state.rect).adjusted(0.5, 0.5, -0.5, -0.5);
	painter.setPen(QPen(line, 1.0));
	painter.setBrush(QColor(tokens.graph));
	painter.drawRoundedRect(frame, 4.0, 4.0);
	if (!state.enabled)
		painter.setOpacity(0.45);

	const QRectF square = spatialFieldSquare(frame.adjusted(10, 10, -10, -10));
	painter.setBrush(Qt::NoBrush);
	painter.setPen(QPen(QColor(tokens.graphGridMajor), 1.0));
	painter.drawEllipse(square);
	painter.drawLine(QPointF(square.center().x(), square.top()), QPointF(square.center().x(), square.bottom()));
	painter.drawLine(QPointF(square.left(), square.center().y()), QPointF(square.right(), square.center().y()));

	// The listener, facing up.
	painter.setPen(Qt::NoPen);
	painter.setBrush(muted);
	painter.drawEllipse(square.center(), 2.5, 2.5);

	for (const SpatialFieldState::Speaker& speaker : state.speakers)
	{
		const QPointF at = speaker.lfe ? QPointF(square.left() + 5.0, square.bottom() - 5.0)
			: spatialFieldPoint(square, speaker.plan);
		const QRectF box(at.x() - 3.5, at.y() - 3.5, 7.0, 7.0);
		QColor fill = ink;
		fill.setAlphaF(static_cast<float>(state.live ? 0.15 + 0.85 * speaker.level : 0.0));
		painter.setPen(QPen(muted, 1.0));
		painter.setBrush(fill);
		painter.drawRect(box);
	}

	if (!state.live)
		return;
	for (const SpatialFieldState::Object& object : state.objects)
	{
		const QPointF at = spatialFieldPoint(square, object.plan, 4.0);
		const qreal radius = 2.5 + 3.5 * object.level;
		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor(tokens.accent));
		painter.drawEllipse(at, radius, radius);
		if (qAbs(object.height) > 0.1)
		{
			painter.setBrush(Qt::NoBrush);
			painter.setPen(QPen(QColor(tokens.accent), 1.0, object.height > 0 ? Qt::SolidLine : Qt::DotLine));
			const qreal ring = radius + 2.0 + 5.0 * qAbs(object.height);
			painter.drawEllipse(at, ring, ring);
		}
	}
}
