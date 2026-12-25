/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <vector>

#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include "Editor/widgets/cards/VstEditorPanel.h"
#include "VstEditorGesture.h"
#include "VstEditorViewport.h"

// The picture of a plug-in's editor, and the fingers, mouse and keys that
// operate it. It takes touch events itself, so Qt makes no mouse events from
// them and no scroller of the shell sees them (docs/PhoneLayout.md).
class VstEditorCanvas : public QWidget
{
	Q_OBJECT
public:
	explicit VstEditorCanvas(VstEditorSource* source, QWidget* parent);
	// Until it is live the canvas stays empty and sends nothing.
	void setLive(bool live);
	bool fitted() const { return viewport.fitted(); }
	void fit();
	// The on-screen keyboard, and with it every key, goes to the plug-in.
	void setKeyboard(bool on);
	bool keyboard() const { return keyboardOn; }
	const VstEditorViewport& picturePlace() const { return viewport; }

signals:
	void zoomChanged();
	void keyboardChanged();

protected:
	bool event(QEvent* event) override;
	void paintEvent(QPaintEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;
	void mouseDoubleClickEvent(QMouseEvent* event) override;
	void wheelEvent(QWheelEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;
	void keyReleaseEvent(QKeyEvent* event) override;
	void inputMethodEvent(QInputMethodEvent* event) override;
	QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
	bool focusNextPrevChild(bool next) override;

private:
	void takePicture(const QRect& dirty);
	void halve(const QRect& dirty);
	double devicePixels() const;
	QPointF corner() const;
	void placeChanged();
	bool live() const { return isLive && source != nullptr; }
	void touched(const QTouchEvent* touch);
	void run(const std::vector<VstEditorGesture::Action>& actions);
	QPoint canvasPoint(const QPointF& at) const;
	void sendPointer(VstEditorSource::Input input, const QPointF& at, int value);
	void sendKey(VstEditorSource::Input input, int key);
	void sendStroke(int key);
	void sendText(const QString& text);

	QPointer<VstEditorSource> source;
	bool isLive = false;
	VstEditorGesture gesture;
	VstEditorViewport viewport;
	// The picture at half its size, kept while the view shows it at less than
	// half (smooth scaling reads only the four nearest pixels).
	QImage half;
	QElapsedTimer clock;
	QTimer pressTimer;
	bool wasFitted = true;
	bool keyboardOn = false;
	bool keyboardSeen = false;
	// Where the pointer last went down, for the keyboard to keep clear of.
	QPointF pressedAt;
};
