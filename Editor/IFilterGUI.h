/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2015  Jonas Thedering

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#pragma once

#include <string>
#include <vector>
#include <QWidget>
#include <QVariantMap>

#include "Editor/widgets/ChannelFlow.h"
#include "Editor/widgets/CommandRowInfo.h"

class IFilterGUI : public QWidget
{
	Q_OBJECT

public:
	IFilterGUI(QWidget* parent = 0);
	virtual ~IFilterGUI();

	// What this row's line sees of the document's channel flow, before its
	// own effect: the names in scope and the channels selected there
	// (computeChannelFlow). A row only reads it; what a Channel: or Copy:
	// line does to the rows below is computed from the lines themselves.
	virtual void setChannelFlow(const ChannelFlowAtLine& flow) {}

	// The device the configuration is edited for now runs at this rate. An
	// application reopening an ASIO entry changes it while the row stays.
	virtual void setDeviceSampleRate(unsigned sampleRate) {}

	virtual void store(QString& command, QString& parameters) = 0;

	virtual void loadPreferences(const QVariantMap& prefs) {}
	virtual void storePreferences(QVariantMap& prefs) {}

	const CommandRowBody& commandRowBody() const { return rowBody; }

protected:
	CommandRowBody rowBody;

signals:
	void updateModel();
	void updateChannels();
};
