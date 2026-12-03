/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QColor>
#include <QIcon>
#include <QString>

struct PhoneControlMetrics;
struct SkinTokens;
class QPainter;
class QRectF;
class QWidget;

// What the phone shell takes from the active skin. The shell's own widgets
// (app bar, banner, sheets, graph bar) paint themselves from SkinTokens, so
// they look right under the Heritage presentation too, which carries no
// style sheet. The one style sheet here resizes widgets that already exist
// (the card header's buttons, the fields in card bodies); SkinManager adds it
// after the skin's own sheet while the phone shell is active.
namespace PhoneStyle
{
// The shared phone sheet, with the @TOKEN@ sentinels already substituted.
QString listSheet(const SkinTokens& tokens);

// The control metrics of the phone layout (docs/PhoneLayout.md): the active
// skin's answer (ISkin::phoneControlMetrics) for the fonts its sheet gives a
// card's text and fields. Under the Heritage presentation the 44 px floor
// stands. Asked after the skin's sheet is applied.
const PhoneControlMetrics& controlMetrics();
// The height of every one-line control in card bodies and sheets.
int controlHeight();
// The height of that one control: the control height, or its own line plus
// 4 px where its font is taller than the body's.
int controlHeight(const QWidget* widget);

// Holds a one-line control at its phone control height through its own
// style sheet, with 1 px of padding above and below its line: border
// included under a slim skin, a content floor of the control height
// otherwise. minimumWidth, when given, is a least width, border
// included. Calling it again replaces the rule it added.
void holdControlHeight(QWidget* widget, int minimumWidth = 0);
// A chip an editor builds after its card (channel chips): held at the
// control height on a phone under a slim skin, left alone elsewhere.
void holdChip(QWidget* chip);
// The general form: outer height (border and margin included), an outer
// width (exact when square, else a least width; 0 for none) and extra
// declarations. A content floor instead of an exact height when exact is
// false.
void holdSize(QWidget* widget, int height, int width, bool square, bool exact, const QString& extra = QString());

// Token colours with the fallbacks the shell needs: a skin that leaves
// borderStrong or onAccent empty gets one derived from its other tokens.
QColor strongBorder(const SkinTokens& tokens);
QColor onAccent(const SkinTokens& tokens);
// The corner radius of a control of the given height: square under a skin
// with square corners, a pill under a round one, the skin's own radius in
// between.
qreal controlRadius(const SkinTokens& tokens, qreal height);

// Glyphs the icon set does not have, drawn in color at size x size.
QIcon overflowIcon(const QColor& color, int size = 20);
// A tinted icon from the resource set, with a quiet disabled variant.
QIcon icon(const QString& resource, const QColor& color, int size = 20);
}
