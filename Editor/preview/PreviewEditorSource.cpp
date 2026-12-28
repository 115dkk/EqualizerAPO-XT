/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PreviewEditorSource.h"

#include <cmath>
#include <iterator>

#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>

namespace
{
// The canvas beside a menu, as the engine host fills it.
constexpr QRgb EmptyCanvas = 0xff202020;
const QRectF RoomBox(520, 366, 220, 30);
constexpr qreal MenuRow = 26;
const char* const rooms[] = { "Small studio booth", "Medium chamber", "Large concert hall", "Cathedral nave",
	"Stairwell", "Tiled kitchen" };

QFont lettering(qreal pixels, bool bold = false)
{
	QFont font = QGuiApplication::font();
	font.setPixelSize(int(pixels));
	font.setBold(bold);
	return font;
}

void drawKnob(QPainter& painter, const QPointF& centre, qreal radius, double value, const QString& name, const QString& text)
{
	constexpr double start = 225.0;
	constexpr double sweep = 270.0;
	const QRectF ring(centre.x() - radius - 7, centre.y() - radius - 7, 2 * radius + 14, 2 * radius + 14);
	painter.setBrush(Qt::NoBrush);
	painter.setPen(QPen(QColor(0x3a, 0x46, 0x4a), 4, Qt::SolidLine, Qt::FlatCap));
	painter.drawArc(ring, int(start * 16), int(-sweep * 16));
	painter.setPen(QPen(QColor(0xe0, 0xa0, 0x5a), 4, Qt::SolidLine, Qt::FlatCap));
	painter.drawArc(ring, int(start * 16), int(-sweep * value * 16));
	QRadialGradient cap(centre - QPointF(radius * 0.3, radius * 0.4), radius * 1.6);
	cap.setColorAt(0, QColor(0x6a, 0x78, 0x7c));
	cap.setColorAt(1, QColor(0x22, 0x2a, 0x2d));
	painter.setPen(QPen(QColor(0x12, 0x18, 0x1a), 1.5));
	painter.setBrush(cap);
	painter.drawEllipse(centre, radius, radius);
	const double angle = (start - sweep * value) * 3.14159265358979 / 180.0;
	const QPointF way(std::cos(angle), -std::sin(angle));
	painter.setPen(QPen(QColor(0xf2, 0xee, 0xe4), 3, Qt::SolidLine, Qt::RoundCap));
	painter.drawLine(centre + way * radius * 0.45, centre + way * radius * 0.85);
	painter.setPen(QColor(0xc4, 0xd0, 0xd0));
	painter.setFont(lettering(12));
	painter.drawText(QRectF(centre.x() - 60, centre.y() + radius + 10, 120, 16), Qt::AlignCenter, name);
	painter.setPen(QColor(0xe0, 0xa0, 0x5a));
	painter.drawText(QRectF(centre.x() - 60, centre.y() + radius + 26, 120, 16), Qt::AlignCenter, text);
}

void drawEditor(QPainter& painter)
{
	painter.setRenderHint(QPainter::Antialiasing);
	const QRectF area(0, 0, PreviewEditorSource::Width, PreviewEditorSource::Height);
	QLinearGradient ground(area.topLeft(), area.bottomLeft());
	ground.setColorAt(0, QColor(0x2f, 0x3a, 0x3e));
	ground.setColorAt(1, QColor(0x1d, 0x25, 0x28));
	painter.fillRect(area, ground);
	painter.fillRect(QRectF(0, 0, area.width(), 48), QColor(0x17, 0x1e, 0x20));
	painter.setPen(QColor(0xf2, 0xee, 0xe4));
	painter.setFont(lettering(20, true));
	painter.drawText(QRectF(24, 0, 300, 48), Qt::AlignVCenter, QStringLiteral("ROOM REVERB"));
	painter.setFont(lettering(12));
	painter.setPen(QColor(0x8c, 0x9c, 0x9e));
	painter.drawText(QRectF(520, 0, 236, 48), Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("Preset 12  Evening hall"));

	// The decay, drawn as an envelope.
	const QRectF screen(24, 66, 732, 120);
	painter.setPen(QPen(QColor(0x12, 0x18, 0x1a), 1));
	painter.setBrush(QColor(0x10, 0x16, 0x18));
	painter.drawRoundedRect(screen, 4, 4);
	painter.setPen(QPen(QColor(0x25, 0x30, 0x33), 1));
	for (int line = 1; line < 12; ++line)
		painter.drawLine(QPointF(screen.left() + line * 61, screen.top() + 1), QPointF(screen.left() + line * 61, screen.bottom() - 1));
	QPainterPath tail(QPointF(screen.left() + 40, screen.bottom()));
	for (int x = 0; x <= 680; ++x)
	{
		const double ripple = 1.0 + 0.10 * std::sin(x * 0.55) + 0.06 * std::sin(x * 0.23 + 1.0);
		tail.lineTo(screen.left() + 40 + x, screen.bottom() - 100.0 * std::exp(-x / 190.0) * ripple);
	}
	tail.lineTo(screen.right() - 12, screen.bottom());
	painter.setPen(QPen(QColor(0xe0, 0xa0, 0x5a), 1.5));
	painter.setBrush(QColor(0xe0, 0xa0, 0x5a, 60));
	painter.drawPath(tail);

	drawKnob(painter, QPointF(90, 260), 34, 0.38, QStringLiteral("Size"), QStringLiteral("38 %"));
	drawKnob(painter, QPointF(230, 260), 34, 0.55, QStringLiteral("Decay"), QStringLiteral("2.40 s"));
	drawKnob(painter, QPointF(370, 260), 34, 0.12, QStringLiteral("Pre-delay"), QStringLiteral("12 ms"));
	drawKnob(painter, QPointF(500, 262), 20, 0.3, QStringLiteral("Low cut"), QStringLiteral("120 Hz"));
	drawKnob(painter, QPointF(590, 262), 20, 0.8, QStringLiteral("High cut"), QStringLiteral("9.2 kHz"));
	drawKnob(painter, QPointF(690, 260), 34, 0.7, QStringLiteral("Mix"), QStringLiteral("70 %"));

	const char* const switches[] = { "Freeze", "Mono in", "Duck" };
	for (int index = 0; index < 3; ++index)
	{
		const QRectF box(40 + index * 110, 370, 14, 14);
		painter.setPen(QPen(QColor(0x8c, 0x9c, 0x9e), 1.2));
		painter.setBrush(index == 1 ? QColor(0xe0, 0xa0, 0x5a) : QColor(0x10, 0x16, 0x18));
		painter.drawRoundedRect(box, 2, 2);
		painter.setPen(QColor(0xc4, 0xd0, 0xd0));
		painter.setFont(lettering(12));
		painter.drawText(QRectF(box.right() + 8, box.top() - 3, 80, 20), Qt::AlignVCenter, QString::fromLatin1(switches[index]));
	}
	painter.setPen(QPen(QColor(0x5a, 0x68, 0x6b), 1));
	painter.setBrush(QColor(0x10, 0x16, 0x18));
	painter.drawRoundedRect(RoomBox, 3, 3);
	painter.setPen(QColor(0xf2, 0xee, 0xe4));
	painter.setFont(lettering(13));
	painter.drawText(RoomBox.adjusted(10, 0, -24, 0), Qt::AlignVCenter, QString::fromLatin1(rooms[2]));
	painter.drawText(RoomBox.adjusted(0, 0, -10, 0), Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("v"));

	painter.setPen(QColor(0x8c, 0x9c, 0x9e));
	painter.setFont(lettering(11));
	painter.drawText(QRectF(24, 430, 732, 24), Qt::AlignVCenter, QStringLiteral("In  -12.4 dB      Out  -9.8 dB"));
}

void drawMenu(QPainter& painter)
{
	const QRectF list(RoomBox.left(), RoomBox.bottom(), RoomBox.width(), MenuRow * qreal(std::size(rooms)));
	painter.fillRect(list, Qt::white);
	painter.setFont(lettering(13));
	for (int index = 0; index < int(std::size(rooms)); ++index)
	{
		const QRectF row(list.left(), list.top() + index * MenuRow, list.width(), MenuRow);
		if (index == 2)
			painter.fillRect(row, QColor(0x00, 0x78, 0xd7));
		painter.setPen(index == 2 ? Qt::white : Qt::black);
		painter.drawText(row.adjusted(10, 0, -6, 0), Qt::AlignVCenter, QString::fromLatin1(rooms[index]));
	}
	painter.setPen(QPen(QColor(0x80, 0x80, 0x80), 1));
	painter.setBrush(Qt::NoBrush);
	painter.drawRect(list.adjusted(0.5, 0.5, -0.5, -0.5));
}
}

QString PreviewEditorSource::title() const
{
	return QStringLiteral("Room Reverb");
}

void PreviewEditorSource::start(double scale)
{
	startedAt = scale;
	size = QSize(int(Width * scale), int(Height * scale));
	picture = QImage();
	sent.clear();
}

void PreviewEditorSource::stop()
{
	++stops;
}

void PreviewEditorSource::send(Input input, const QPoint& position, int value)
{
	sent.append({ input, position, value });
}

void PreviewEditorSource::answerOpened()
{
	emit opened();
	showMenu(false);
}

void PreviewEditorSource::answerFailed(const QString& message)
{
	emit failed(message);
}

void PreviewEditorSource::answerClosed()
{
	emit closed();
}

void PreviewEditorSource::showMenu(bool shown)
{
	const int height = shown ? int((RoomBox.bottom() + MenuRow * qreal(std::size(rooms))) * startedAt) : size.height();
	picture = QImage(size.width(), qMax(size.height(), height), QImage::Format_RGB32);
	picture.fill(EmptyCanvas);
	QPainter painter(&picture);
	painter.scale(startedAt, startedAt);
	drawEditor(painter);
	if (shown)
		drawMenu(painter);
	painter.end();
	emit canvasChanged(picture.rect());
}
