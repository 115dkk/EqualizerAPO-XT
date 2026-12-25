/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <functional>

#include <QPointer>
#include <QWidget>

class PhoneIconButton;
class PhoneTitleButton;
class QBoxLayout;
class QLabel;
class SheetProgress;
class VstEditorCanvas;
class VstEditorSource;

// The phone's view of a plug-in's own editor (docs/PhoneLayout.md): a bar with
// the way back, and the plug-in's picture under it. An editor wider than it is
// tall turns the window to landscape while the view is open (PhoneScreen). Like a BottomSheet it is a
// child over the whole window that closes on Back and deletes itself.
// openVstEditorPanel (Editor/widgets/cards/VstEditorPanel.h) opens it.
class VstEditorView : public QWidget
{
	Q_OBJECT
public:
	VstEditorView(QWidget* window, VstEditorSource* source, std::function<void()> showParameters);
	~VstEditorView() override;
	void open();

public slots:
	void dismiss();

protected:
	bool event(QEvent* event) override;
	void paintEvent(QPaintEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;
	void keyReleaseEvent(QKeyEvent* event) override;
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	enum class State { Opening, Shown, Failed };
	void setState(State next);
	void fail(const QString& message);
	void sourceGone();
	void turnFor(const QSize& editor);
	void layBar(bool upright);
	void place();
	void dress();
	void holdFocus();

	QPointer<QWidget> host;
	QPointer<VstEditorSource> source;
	std::function<void()> showParameters;
	QWidget* bar = nullptr;
	QBoxLayout* barLayout = nullptr;
	QString name;
	PhoneTitleButton* title = nullptr;
	PhoneIconButton* fitButton = nullptr;
	PhoneIconButton* keyboardButton = nullptr;
	PhoneIconButton* parametersButton = nullptr;
	VstEditorCanvas* canvas = nullptr;
	SheetProgress* progress = nullptr;
	QWidget* notice = nullptr;
	QLabel* sentence = nullptr;
	QLabel* detail = nullptr;
	State state = State::Opening;
	bool wasShown = false;
	bool closing = false;
};
