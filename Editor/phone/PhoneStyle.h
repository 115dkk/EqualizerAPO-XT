/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QColor>
#include <QIcon>
#include <QString>

struct SkinTokens;
class QPainter;
class QRectF;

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
