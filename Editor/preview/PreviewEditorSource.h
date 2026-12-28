/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

// Host preview only (EAPO_HOST_PREVIEW): a plug-in editor without a plug-in,
// for the phone gallery and the touch check. It draws a small reverb of its
// own and keeps what the view sends it.

#include <QImage>
#include <QList>
#include <QPoint>
#include <QSize>

#include "Editor/widgets/cards/VstEditorPanel.h"

class PreviewEditorSource final : public VstEditorSource
{
	Q_OBJECT
public:
	struct Sent
	{
		Input input = Input::PointerMove;
		QPoint at;
		int value = 0;
	};
	// The editor's size at scale 1.
	static constexpr int Width = 780;
	static constexpr int Height = 470;

	using VstEditorSource::VstEditorSource;
	QString title() const override;
	void start(double scale) override;
	void stop() override;
	void send(Input input, const QPoint& position, int value) override;
	const QImage& canvas() const override { return picture; }
	QSize editorSize() const override { return size; }

	// What the engine host would answer next.
	void answerOpened();
	void answerFailed(const QString& message);
	void answerClosed();
	// The room list drops down, past the editor's lower edge, or closes.
	void showMenu(bool shown);

	QList<Sent> sent;
	double startedAt = 0.0;
	int stops = 0;

private:
	QImage picture;
	QSize size;
};
