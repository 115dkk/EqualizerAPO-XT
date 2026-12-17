/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QList>
#include <QString>
#include <QWidget>

#include "Editor/skins/SpatialFieldState.h"
#include "runtime/ipc/SpatialBeacon.h"

class QTimer;

// The SpatialObjects card's field: the listener from above, the speakers of
// the line's layout and the objects the engine is rendering on the selected
// device. The widget owns the data and reads the engine's publication while
// it is visible; the active skin paints all of it (ISkin::paintSpatialField).
// It takes no input.
class SpatialFieldView : public QWidget
{
	Q_OBJECT

public:
	struct LayoutSpeaker
	{
		QString name;
		double azimuth = 0.0;   // degrees, clockwise from the front
		double elevation = 0.0; // degrees, up
		bool lfe = false;
	};

	explicit SpatialFieldView(QWidget* parent = nullptr);

	void setSpeakers(const QList<LayoutSpeaker>& speakers);
	// The device whose engine publishes the objects, as its GUID with
	// braces. Empty stops reading.
	void setEndpoint(const QString& endpointGuid);
	// A fixed picture instead of the engine's: the gallery and the tests.
	void setSnapshot(const eapo::ipc::spatial::Snapshot& snapshot);

	// Whether the device's engine publishes anything for this line.
	bool published() const { return hasPublication; }
	const eapo::ipc::spatial::Snapshot& snapshot() const { return current; }

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

signals:
	// The publication appeared or went away, or its state or its counts of
	// objects changed: what the card's status line says.
	void statusChanged();

protected:
	void paintEvent(QPaintEvent* event) override;
	void showEvent(QShowEvent* event) override;
	void hideEvent(QHideEvent* event) override;
	void changeEvent(QEvent* event) override;

private:
	void poll();
	// Takes a read and returns when to read again.
	int adopt(const eapo::ipc::spatial::Snapshot& snapshot, bool present);
	SpatialFieldState buildState() const;

	QList<LayoutSpeaker> layout;
	QString endpoint;
	eapo::ipc::spatial::Snapshot current;
	bool hasPublication = false;
	bool fixed = false;
	QTimer* timer = nullptr;
};
