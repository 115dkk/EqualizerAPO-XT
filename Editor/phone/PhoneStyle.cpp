/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneStyle.h"

#include <QGuiApplication>
#include <QPainter>
#include <QPixmap>

#include "Editor/SkinTokens.h"
#include "Editor/helpers/GUIHelper.h"
#include "Editor/skins/SkinThemeData.h"
#include "PhoneLayout.h"

namespace PhoneStyle
{
QString listSheet(const SkinTokens& tokens)
{
	// Later rules of equal weight win, and this sheet comes after the skin's,
	// so each selector repeats the skin's own spelling (object name and the
	// property it keys on) with the header in front to outweigh it.
	//
	// Card header: every control a finger aims at is a 48 px square. The
	// margin keeps the drawn cap (power) or glyph at the skin's size inside
	// that square; the hit area is the whole widget.
	//
	// Card bodies: a value the user types into is at least 44 px tall.
	static const char* const sheet =
		"QWidget#FilterCardHeader { min-height: @HEADER@px; }"
		"QWidget#FilterCardHeader QToolButton#FilterCardIconButton,"
		"QWidget#FilterCardHeader QToolButton#FilterCardIconButton[headerAction=\"true\"],"
		"QWidget#FilterCardHeader QToolButton#FilterCardIconButton[powerToggle=\"true\"] {"
		" min-width: @CAP@px; max-width: @CAP@px; min-height: @CAP@px; max-height: @CAP@px;"
		" margin: @INSET@px; padding: 0px; }"
		// The tab bar is hidden (the document sheet replaces it); its pane
		// keeps no rule under the app bar.
		"QTabWidget#MainTabWidget::pane { border: none; margin: 0px; padding: 0px; }"
		// The graph panel's source fields are tap targets too.
		"QComboBox#AnalysisFormCombo, QAbstractSpinBox#AnalysisFormSpin {"
		" min-height: @DOCKFIELD@px; max-height: @DOCKFIELD@px; }"
		"QWidget#FilterCardBody QLineEdit, QWidget#FilterCardBody QAbstractSpinBox {"
		" min-height: @FIELD@px; max-height: 1000px; }"
		"QWidget#FilterCardBody QComboBox[filterSelector=\"true\"],"
		"QWidget#FilterCardBody QComboBox[paramSelector=\"true\"],"
		"QWidget#FilterCardBody QComboBox { min-height: @FIELD@px; max-height: 1000px; }"
		// A spin box's own line edit fills the box; the box carries the height.
		"QWidget#FilterCardBody QAbstractSpinBox > QLineEdit { min-height: 0px; }";
	QString qss = QString::fromLatin1(sheet);
	const int inset = 6;
	qss.replace(QLatin1String("@HEADER@"), QString::number(PhoneLayout::CardHeaderHeight));
	qss.replace(QLatin1String("@CAP@"), QString::number(PhoneLayout::TouchTarget - 2 * inset));
	qss.replace(QLatin1String("@INSET@"), QString::number(inset));
	qss.replace(QLatin1String("@FIELD@"), QString::number(PhoneLayout::FieldHeight));
	qss.replace(QLatin1String("@DOCKFIELD@"), QString::number(PhoneLayout::FieldHeight - 8));
	return SkinThemeData::substituteTokens(qss, tokens);
}

QColor strongBorder(const SkinTokens& tokens)
{
	const QColor strong(tokens.borderStrong);
	if (strong.isValid())
		return strong;
	// Halfway between the hairline and the muted ink: a control's outline
	// must show on the surface, where the hairline alone is meant to recede.
	const QColor border(tokens.border);
	const QColor muted(tokens.mutedText);
	return QColor((border.red() + muted.red()) / 2, (border.green() + muted.green()) / 2,
		(border.blue() + muted.blue()) / 2);
}

QColor onAccent(const SkinTokens& tokens)
{
	const QColor given(tokens.onAccent);
	if (given.isValid())
		return given;
	const QColor accent(tokens.accent);
	const double luminance = 0.2126 * accent.redF() + 0.7152 * accent.greenF() + 0.0722 * accent.blueF();
	return luminance > 0.55 ? QColor(QStringLiteral("#0f1216")) : QColor(Qt::white);
}

qreal controlRadius(const SkinTokens& tokens, qreal height)
{
	if (tokens.borderRadius <= 0)
		return 0;
	if (tokens.borderRadius >= 8)
		return height / 2;
	return tokens.borderRadius;
}

QIcon overflowIcon(const QColor& color, int size)
{
	QIcon result;
	for (const qreal scale : { 1.0, 2.0, 3.0 })
	{
		for (const QIcon::Mode mode : { QIcon::Normal, QIcon::Disabled })
		{
			QPixmap pixmap(qRound(size * scale), qRound(size * scale));
			pixmap.setDevicePixelRatio(scale);
			pixmap.fill(Qt::transparent);
			QPainter painter(&pixmap);
			painter.setRenderHint(QPainter::Antialiasing);
			QColor ink = color;
			if (mode == QIcon::Disabled)
				ink.setAlphaF(ink.alphaF() * 0.35);
			painter.setPen(Qt::NoPen);
			painter.setBrush(ink);
			const qreal dot = size / 9.0;
			for (int i = -1; i <= 1; ++i)
				painter.drawEllipse(QPointF(size / 2.0, size / 2.0 + i * size * 0.28), dot, dot);
			painter.end();
			result.addPixmap(pixmap, mode);
		}
	}
	return result;
}

QIcon icon(const QString& resource, const QColor& color, int size)
{
	return GUIHelper::tintedIcon(resource, color, size);
}
}
