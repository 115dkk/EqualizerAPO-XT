/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 Mephistos (DCinside)
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The Qt owner of PanelFeedEngine. It maps the environment kill switches,
	starts the feed before the editor session and drives tick() from a GUI-thread
	timer. PanelFeedEngine documents the audio behavior and threading contract.
*/

#pragma once

#include <QObject>
#include <QTimer>

#include "Editor/helpers/PanelFeedEngine.h"

class VSTPluginInstance;

class PanelPreviewFeeder final : public QObject
{
	Q_OBJECT

public:
	PanelPreviewFeeder();
	~PanelPreviewFeeder() override;

	// Opening capture precedes the editor; attach starts the timer afterwards.
	bool open();
	float sampleRate() const;
	bool attach(VSTPluginInstance* effect);
	void stop();

private slots:
	void pump();

private:
	PanelFeedEngine engine;
	QTimer pumpTimer;
};
