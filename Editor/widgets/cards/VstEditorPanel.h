/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <functional>

#include <QImage>
#include <QObject>
#include <QPoint>
#include <QRect>
#include <QString>

class QWidget;

// A plug-in's own editor that another process shows as pictures (the phone's
// engine host under Wine). GUI-thread interface; the source does its work on a
// worker thread. Positions are pixels of the canvas, which holds the editor at
// its top left and grows to the right and down while the plug-in's menus are
// open.
class VstEditorSource : public QObject
{
	Q_OBJECT
public:
	enum class Input
	{
		PointerMove, // value unused
		PointerDown, // value: 0 left button, 1 right button
		PointerUp, // value: as PointerDown
		Wheel, // value: 120 per notch, positive away from the user
		KeyDown, // value: Windows virtual key
		KeyUp, // value: Windows virtual key
		Text // value: one UTF-16 unit
	};
	using QObject::QObject;
	virtual QString title() const = 0;
	// Asks the host to open the editor at scale (0.5 to 4). Answers with
	// opened() or failed(), never from inside the call.
	virtual void start(double scale) = 0;
	// Closes the editor and stores what the user changed in it. Without a
	// started editor it does nothing. No canvas signal follows.
	virtual void stop() = 0;
	virtual void send(Input input, const QPoint& position, int value) = 0;
	// The latest picture (Format_RGB32); null before the first one.
	virtual const QImage& canvas() const = 0;
	// The editor's own size inside the canvas, without its open menus.
	virtual QSize editorSize() const = 0;
signals:
	void opened();
	// The canvas changed inside dirty. A changed size sends the whole canvas.
	void canvasChanged(const QRect& dirty);
	// The editor could not be opened or stopped working; message is the host's
	// plain first line, or empty. The source is stopped.
	void failed(const QString& message);
	// The plug-in or the card behind the source is gone; the view must close
	// and not touch the source again.
	void closed();
};

bool vstEditorPanelAvailable();
// Opens the view over parent's window and starts source. showParameters, when
// set, opens the parameter sheet over the view. False when there is no view.
bool openVstEditorPanel(QWidget* parent, VstEditorSource* source, std::function<void()> showParameters);
