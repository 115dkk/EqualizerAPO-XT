/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QAbstractButton>

// The analysis dock's title on a phone: a 48 px bar at the bottom edge with
// the word Graph, the peak readout and a chevron. A tap expands or collapses
// the dock.
class PhoneGraphBar : public QAbstractButton
{
	Q_OBJECT
public:
	explicit PhoneGraphBar(QWidget* parent = nullptr);
	void setExpanded(bool expanded);
	// The bar's word and the readout's caption; the window passes the dock's
	// own translated texts so the bar says what the expanded panel says.
	void setTexts(const QString& title, const QString& peakCaption);
	// The peak readout as the dock shows it ("0.0 dB"), and its severity
	// property ("normal", "warning", "danger").
	void setPeak(const QString& value, const QString& severity);
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

protected:
	void paintEvent(QPaintEvent* event) override;

private:
	bool expanded = false;
	QString caption;
	QString peak;
	QString severity;
};
